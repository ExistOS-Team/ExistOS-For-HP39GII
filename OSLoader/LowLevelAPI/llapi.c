#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "timers.h"

#include "board_up.h"
#include "display_up.h"
#include "keyboard_up.h"
#include "rtc_up.h"
#include "services.h"

#include "llapi.h"
#include "llapi_code.h"

#include "../debug.h"

#include "FTL_up.h"
#include "mmu.h"
#include "vmMgr.h"

#include "tusb.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

#define VM_CONTEXT_WORDS        (17U)
#define VM_CONTEXT_DEPTH        (5U)
#define VM_SAVED_CONTEXT_WORDS  (VM_CONTEXT_WORDS * VM_CONTEXT_DEPTH)

#ifdef ENABLE_AUIDIOOUT
void pcm_buffer_load(void *pcmdat);
#endif

QueueHandle_t LLAPI_Queue = NULL;
QueueHandle_t LLIRQ_Queue = NULL;
QueueHandle_t LLAPI_KBDQueue = NULL;

extern volatile uint32_t g_CDC_TransTo;
extern volatile uint32_t g_latest_key_status;

uint32_t vm_irq_stack_address = 0U, vm_svc_stack_address = 0U;
uint32_t vm_irq_vector_address = 0U, vm_svc_vector_address = 0U;

volatile bool vm_enable_irq = false;
volatile bool vm_in_exception = false;
volatile bool vm_key_input_enable = false;
volatile bool vm_serial_enable = false;
volatile bool g_llapi_fin = true;

TimerHandle_t vm_timer = NULL;
TaskHandle_t vm_sys = NULL;

volatile uint32_t vm_saved_context[VM_SAVED_CONTEXT_WORDS] __attribute__((section(".cached_bss.vm_saved_context"))); /* {SPSR, R0-R14, ret_PC} */
volatile uint32_t context_ptr = 0U;

volatile bool isSaved = false;
volatile uint32_t curExp = 0U;

/* Caller must hold taskENTER_CRITICAL() and pass a kernel/stack buffer (never direct VM RAM). */
static void vm_load_context(const uint32_t *from, bool add_pc_4)
{
    if ((vm_sys == NULL) || (from == NULL)) {
        return;
    }

    if (!isSaved) {
        if ((from >= (const uint32_t *)vm_saved_context) &&
            (from <= (const uint32_t *)&vm_saved_context[VM_SAVED_CONTEXT_WORDS - 1U])) {
            INFO("Context has been Loaded!\n");
        }
    }
    isSaved = false;

    uint32_t *pRegFram = (uint32_t *)((volatile uint32_t *)vm_sys)[1];
    pRegFram -= VM_CONTEXT_WORDS;
    memcpy(pRegFram, from, VM_CONTEXT_WORDS * sizeof(uint32_t));

    /*
     * Enforce User mode (0x10) and preserve ONLY N,Z,C,V (bits 31:28) and T (bit 5).
     * Hardware IRQ/FIQ mask bits (I=bit 7, F=bit 6) and privileged modes are always cleared
     * so unprivileged VM code can never disable hardware interrupts or escalate privilege.
     */
    pRegFram[0] = (pRegFram[0] & 0xF0000020U) | 0x10U;
    if (add_pc_4) {
        pRegFram[16] += 4U;
    }
}

/* Caller must hold taskENTER_CRITICAL(). */
static bool vm_save_context_locked(void)
{
    if (vm_sys == NULL) {
        return false;
    }

    if ((context_ptr + VM_CONTEXT_WORDS) > VM_SAVED_CONTEXT_WORDS) {
        INFO("vm_save_context: saved context stack overflow (%lu)\n", (unsigned long)context_ptr);
        return false;
    }

    isSaved = true;

    uint32_t *pRegFram = (uint32_t *)((volatile uint32_t *)vm_sys)[1];
    pRegFram -= VM_CONTEXT_WORDS;
    memcpy((uint32_t *)&vm_saved_context[context_ptr], pRegFram, VM_CONTEXT_WORDS * sizeof(uint32_t));
    context_ptr += VM_CONTEXT_WORDS;
    return true;
}

void vm_save_context(void)
{
    taskENTER_CRITICAL();
    (void)vm_save_context_locked();
    taskEXIT_CRITICAL();
}

static bool get_saved_context(uint32_t *to_addr)
{
    uint32_t tmp[VM_CONTEXT_WORDS];

    if (to_addr == NULL) {
        return false;
    }

    taskENTER_CRITICAL();
    if (context_ptr < VM_CONTEXT_WORDS) {
        taskEXIT_CRITICAL();
        INFO("No saved context!\n");
        return false;
    }
    context_ptr -= VM_CONTEXT_WORDS;
    memcpy(tmp, (const void *)&vm_saved_context[context_ptr], sizeof(tmp));
    taskEXIT_CRITICAL();

    /* Copy to VM memory outside critical section so page faults work safely. */
    memcpy(to_addr, tmp, sizeof(tmp));
    return true;
}

void vm_jump_irq(void)
{
    if (vm_sys == NULL) {
        return;
    }

    if (vm_in_exception && (curExp == EXCEPTION_IRQ)) {
        INFO("Reenter IRQ Exception!\n");
        return;
    }

    curExp = EXCEPTION_IRQ;
    vm_in_exception = true;

    uint32_t *pRegFram = (uint32_t *)((volatile uint32_t *)vm_sys)[1];
    pRegFram -= 16;
    pRegFram[-1] = 0x10U;
    pRegFram[15] = vm_irq_vector_address;
    pRegFram[13] = vm_irq_stack_address;
}

static void vm_jump_svc(void)
{
    if (vm_sys == NULL) {
        return;
    }

    curExp = EXCEPTION_SWI;
    vm_in_exception = true;

    uint32_t *pRegFram = (uint32_t *)((volatile uint32_t *)vm_sys)[1];
    pRegFram -= 16;
    pRegFram[-1] = 0x10U;
    pRegFram[15] = vm_svc_vector_address;
    pRegFram[13] = vm_svc_stack_address;
}

void vm_set_irq_num(uint32_t IRQNum, uint32_t r1, uint32_t r2, uint32_t r3)
{
    if (vm_sys == NULL) {
        return;
    }

    uint32_t *pRegFram = (uint32_t *)((volatile uint32_t *)vm_sys)[1];
    pRegFram -= 16;
    pRegFram[0] = IRQNum;
    pRegFram[1] = r1;
    pRegFram[2] = r2;
    pRegFram[3] = r3;
}

void tickTimer(TimerHandle_t xTimer)
{
    (void)xTimer;
    LLIRQ_Info_t curIRQ = {0};

    if (vm_enable_irq && (LLIRQ_Queue != NULL)) {
        curIRQ.IRQNum = LL_IRQ_TIMER;
        /* Non-blocking send: never block inside FreeRTOS Timer Service task */
        (void)xQueueSend(LLIRQ_Queue, &curIRQ, 0);
    }
}

void LLIO_NotifySerialRxAvailable(void)
{
    LLIRQ_Info_t curIRQ = {0};

    if (vm_serial_enable && vm_enable_irq && (LLIRQ_Queue != NULL)) {
        curIRQ.IRQNum = LL_IRQ_SERIAL;
        curIRQ.r1 = 1U;
        /* Non-blocking send: never block inside TinyUSB callback */
        (void)xQueueSend(LLIRQ_Queue, &curIRQ, 0);
    }
}

void LLIO_NotifySerialTxAvailable(void)
{
    LLIRQ_Info_t curIRQ = {0};

    if (vm_serial_enable && vm_enable_irq && (LLIRQ_Queue != NULL)) {
        curIRQ.IRQNum = LL_IRQ_SERIAL;
        curIRQ.r1 = 2U;
        (void)xQueueSend(LLIRQ_Queue, &curIRQ, 0);
    }
}

void LL_CheckIRQAndTrap(void)
{
    LLIRQ_Info_t curIRQ;

    if (!vm_enable_irq || vm_in_exception || (LLIRQ_Queue == NULL)) {
        return;
    }

    if (xQueueReceive(LLIRQ_Queue, &curIRQ, 0) == pdTRUE) {
        taskENTER_CRITICAL();
        if (!g_vm_in_pagefault && vm_enable_irq && !vm_in_exception && g_llapi_fin) {
            if (vm_save_context_locked()) {
                vm_jump_irq();
                vm_set_irq_num(curIRQ.IRQNum, curIRQ.r1, curIRQ.r2, curIRQ.r3);
            }
        }
        taskEXIT_CRITICAL();
    }
}

void LLIRQ_task(void *pvParameters)
{
    (void)pvParameters;
    LLIRQ_Info_t curIRQ;

    if (g_boot_events != NULL) {
        (void)xEventGroupWaitBits(g_boot_events, EVT_LLAPI_READY, pdFALSE, pdTRUE, portMAX_DELAY);
    }

    for (;;) {
        if (LLIRQ_Queue == NULL) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        while (xQueueReceive(LLIRQ_Queue, &curIRQ, portMAX_DELAY) == pdTRUE) {
            for (;;) {
                taskENTER_CRITICAL();
                if (!g_vm_in_pagefault && vm_enable_irq && !vm_in_exception && g_llapi_fin) {
                    if (vm_save_context_locked()) {
                        vm_jump_irq();
                        vm_set_irq_num(curIRQ.IRQNum, curIRQ.r1, curIRQ.r2, curIRQ.r3);
                    }
                    taskEXIT_CRITICAL();
                    break;
                }
                taskEXIT_CRITICAL();
                vTaskDelay(1);
            }
        }
    }
}

bool LLIRQ_enable(bool enable)
{
    taskENTER_CRITICAL();
    bool ret = vm_enable_irq;
    vm_enable_irq = enable;
    taskEXIT_CRITICAL();
    return ret;
}

void LLIRQ_ClearIRQs(void)
{
    if (LLIRQ_Queue != NULL) {
        xQueueReset(LLIRQ_Queue);
    }
}

void LLAPI_ClearAPIs(void)
{
    if (LLAPI_Queue != NULL) {
        xQueueReset(LLAPI_Queue);
    }
}

void LLAPI_init(TaskHandle_t upSys)
{
    vm_sys = upSys;
    LLAPI_Queue = xQueueCreate(8, sizeof(LLAPI_CallInfo_t));
    LLIRQ_Queue = xQueueCreate(8, sizeof(LLIRQ_Info_t));
    vm_timer = xTimerCreate("Tick Timer", pdMS_TO_TICKS(10), pdTRUE, NULL, tickTimer);
    if ((LLAPI_Queue == NULL) || (LLIRQ_Queue == NULL) || (vm_timer == NULL)) {
        INFO("LLAPI_init: failed to allocate queue/timer\n");
    }
}



static bool g_ui_first_frame_seen = false;

static inline void llapi_mark_ui_ready(void)
{
    if (!g_ui_first_frame_seen && g_boot_events != NULL) {
        g_ui_first_frame_seen = true;
        (void)xEventGroupSetBits(g_boot_events, EVT_UI_READY);
    }
}

void __attribute__((target("thumb"))) LLAPI_Task_thumb_entry(void)
{
    LLAPI_CallInfo_t currentCall;

    for (;;) {
        if (LLAPI_Queue == NULL) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        while (xQueueReceive(LLAPI_Queue, &currentCall, portMAX_DELAY) == pdTRUE) {
            taskENTER_CRITICAL();
            g_llapi_fin = false;
            taskEXIT_CRITICAL();

            if (currentCall.task != NULL) {
                vTaskSuspend(currentCall.task);
            }

            switch (currentCall.SWINum) {
            case LL_SWI_SET_IRQ_STACK:
                vm_irq_stack_address = currentCall.para0;
                LLAPI_INFO("SET vm_irq_stack_address:%08lx\n", (unsigned long)vm_irq_stack_address);
                break;

            case LL_SWI_SET_IRQ_VECTOR:
                vm_irq_vector_address = currentCall.para0;
                LLAPI_INFO("SET vm_irq_vector_address:%08lx\n", (unsigned long)vm_irq_vector_address);
                break;

            case LL_SWI_SET_SVC_STACK:
                vm_svc_stack_address = currentCall.para0;
                LLAPI_INFO("SET vm_svc_stack_address:%08lx\n", (unsigned long)vm_svc_stack_address);
                break;

            case LL_SWI_SET_SVC_VECTOR:
                vm_svc_vector_address = currentCall.para0 + 4U;
                LLAPI_INFO("SET vm_svc_vector_address:%08lx\n", (unsigned long)vm_svc_vector_address);
                break;

            case LL_SWI_ENABLE_TIMER: {
                uint32_t enable = currentCall.para0;
                uint32_t period_ms = currentCall.para1;
                if (vm_timer == NULL) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                if (enable != 0U) {
                    TickType_t ticks = pdMS_TO_TICKS(period_ms);
                    if ((period_ms == 0U) || (ticks == 0U)) {
                        *currentCall.pRet = (uint32_t)-1;
                        break;
                    }
                    (void)xTimerChangePeriod(vm_timer, ticks, pdMS_TO_TICKS(10));
                    (void)xTimerStart(vm_timer, pdMS_TO_TICKS(10));
                } else {
                    (void)xTimerStop(vm_timer, pdMS_TO_TICKS(10));
                }
                *currentCall.pRet = 0U;
                LLAPI_INFO("Set Timer:%lu,%lu ms\n", (unsigned long)enable, (unsigned long)period_ms);
                break;
            }

            case LL_SWI_ENABLE_IRQ:
                taskENTER_CRITICAL();
                vm_enable_irq = (currentCall.para0 != 0U);
                taskEXIT_CRITICAL();
                LLAPI_INFO("enable IRQ:%d\n", vm_enable_irq);
                break;

            case LL_SWI_GET_CONTEXT: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, VM_CONTEXT_WORDS * sizeof(uint32_t), PERM_W)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                if (!get_saved_context((uint32_t *)currentCall.para0)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                *currentCall.pRet = 0U;
                LLAPI_INFO("GET_CONTEXT:%08lx\n", (unsigned long)currentCall.para0);
                break;
            }

            case LL_SWI_RESTORE_CONTEXT: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, VM_CONTEXT_WORDS * sizeof(uint32_t), PERM_R)) {
                    INFO("FAIL TO RESTORE CONTEXT: MEM CAN NOT READ!\n");
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                /* Copy from VM memory before entering critical section so page faults work cleanly. */
                uint32_t ctx_buf[VM_CONTEXT_WORDS];
                memcpy(ctx_buf, (const void *)currentCall.para0, sizeof(ctx_buf));

                taskENTER_CRITICAL();
                vm_load_context(ctx_buf, false);
                vm_enable_irq = (currentCall.para1 != 0U);
                vm_in_exception = false;
                curExp = 0U;
                taskEXIT_CRITICAL();
                LLAPI_INFO("RESTORE_CONTEXT:%08lx\n", (unsigned long)currentCall.para0);
                break;
            }

            case LL_SWI_SET_CONTEXT: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, VM_CONTEXT_WORDS * sizeof(uint32_t), PERM_R)) {
                    INFO("FAIL TO SET CONTEXT: MEM CAN NOT READ!\n");
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                uint32_t ctx_buf[VM_CONTEXT_WORDS];
                memcpy(ctx_buf, (const void *)currentCall.para0, sizeof(ctx_buf));

                taskENTER_CRITICAL();
                vm_load_context(ctx_buf, false);
                vm_enable_irq = (currentCall.para1 != 0U);
                taskEXIT_CRITICAL();
                LLAPI_INFO("SET_CONTEXT:%08lx\n", (unsigned long)currentCall.para0);
                break;
            }

            case LL_SWI_WRITE_STRING1: {
                uint32_t addr = currentCall.para0;
                if (!vmMgr_checkUserRangeValid(addr, 1U, PERM_R)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                uint32_t written = 0U;
                for (uint32_t i = 0U; i < 400U; i++) {
                    uint32_t cur = addr + i;
                    if ((cur < addr) || !vmMgr_checkUserRangeValid(cur, 1U, PERM_R)) {
                        break;
                    }
                    char ch = *((const char *)cur);
                    if (ch == '\0') {
                        break;
                    }
                    if (g_CDC_TransTo == CDC_PATH_SYS && usb_service_is_active()) {
                        tud_cdc_write_char(ch);
                    }
                    putchar((unsigned char)ch);
                    written++;
                }
                if (g_CDC_TransTo == CDC_PATH_SYS && usb_service_is_active()) {
                    tud_cdc_write_flush();
                }
                *currentCall.pRet = written;
                break;
            }

            case LL_SWI_WRITE_STRING2: {
                uint32_t len = currentCall.para1;
                if (len == 0U) {
                    *currentCall.pRet = 0U;
                    break;
                }
                if (!vmMgr_checkUserRangeValid(currentCall.para0, len, PERM_R)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                const char *s = (const char *)currentCall.para0;
                for (uint32_t i = 0U; i < len; i++) {
                    if (g_CDC_TransTo == CDC_PATH_SYS && usb_service_is_active()) {
                        tud_cdc_write_char(s[i]);
                    }
                    putchar((unsigned char)s[i]);
                }
                if (g_CDC_TransTo == CDC_PATH_SYS && usb_service_is_active()) {
                    tud_cdc_write_flush();
                }
                *currentCall.pRet = len;
                break;
            }

            case LL_SWI_PUT_CH: {
                putchar((int)(currentCall.para0 & 0xFFU));
                if (g_CDC_TransTo == CDC_PATH_SYS && usb_service_is_active()) {
                    tud_cdc_write_char((char)(currentCall.para0 & 0xFFU));
                    tud_cdc_write_flush();
                }
                *currentCall.pRet = 0U;
                break;
            }

            case LL_SWI_SERIAL_RX_COUNT:
                *currentCall.pRet = usb_service_is_active() ? tud_cdc_available() : 0U;
                INFO("get cnt:%lu\n", (unsigned long)*currentCall.pRet);
                break;

            case LL_SWI_SERIAL_GETCH:
                *currentCall.pRet = usb_service_is_active() ? (uint32_t)tud_cdc_read_char() : (uint32_t)-1;
                break;

            case LL_SWI_SET_KEY_REPORT:
                vm_key_input_enable = (currentCall.para0 != 0U);
                break;

            case LL_SWI_SET_SERIALPORT:
                vm_serial_enable = (currentCall.para0 != 0U);
                break;

            case LL_SWI_DISPLAY_SET_INDICATION:
                DisplaySetIndicate((int)currentCall.para0, (int)currentCall.para1);
                break;

            case LL_SWI_DISPLAY_FLUSH: {
                if (!vmMgr_checkUserRangeValid(currentCall.sp, sizeof(uint32_t), PERM_R)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }

                uint32_t y1_val = 0U;
                memcpy(&y1_val, (const void *)currentCall.sp, sizeof(y1_val));

                uint32_t x0 = currentCall.para1;
                uint32_t y0 = currentCall.para2;
                uint32_t x1 = currentCall.para3;
                uint32_t y1 = y1_val;

                if ((x0 > x1) || (y0 > y1) || (x1 >= 256U) || (y1 >= 127U)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }

                uint32_t bufSize = (x1 - x0 + 1U) * (y1 - y0 + 1U);
                if (!vmMgr_checkUserRangeValid(currentCall.para0, bufSize, PERM_R)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }

                /* Block until LCDIF DMA finishes reading vrambuf so VM cannot tear/evict it */
                DisplayFlushArea(x0, y0, x1, y1, (uint8_t *)currentCall.para0, true);
                llapi_mark_ui_ready();
                *currentCall.pRet = 0U;
                break;
            }

            case LL_SWI_DISPLAY_FLUSH_4BPP: {
                if (!vmMgr_checkUserRangeValid(currentCall.sp, sizeof(uint32_t), PERM_R)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }

                uint32_t y1_val = 0U;
                memcpy(&y1_val, (const void *)currentCall.sp, sizeof(y1_val));

                uint32_t x0 = currentCall.para1;
                uint32_t y0 = currentCall.para2;
                uint32_t x1 = currentCall.para3;
                uint32_t y1 = y1_val;

                if ((x0 > x1) || (y0 > y1) || (x1 >= 256U) || (y1 >= 127U)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }

                uint32_t row_off = y0 * 128U;
                uint32_t row_bytes = (y1 - y0 + 1U) * 128U;
                if (currentCall.para0 > UINT32_MAX - row_off ||
                    !vmMgr_checkUserRangeValid(currentCall.para0 + row_off, row_bytes, PERM_R)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }

                DisplayFlushArea4bpp(x0, y0, x1, y1, (const uint8_t *)currentCall.para0, true);
                llapi_mark_ui_ready();
                *currentCall.pRet = 0U;
                break;
            }

            case LL_SWI_DISPLAY_SET_CONTRAST: {
                extern uint32_t g_lcd_contrast;
                g_lcd_contrast = currentCall.para0 & 0x7FU;
                DisplaySetContrast((uint8_t)g_lcd_contrast);
                *currentCall.pRet = 0U;
                break;
            }

            case LL_SWI_CLKCTL_GET_DIV: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, 3U * sizeof(uint32_t), PERM_W)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                uint32_t divs[3] = {0U, 0U, 0U};
                portGetCoreFreqDIV(&divs[0], &divs[1], &divs[2]);
                memcpy((void *)currentCall.para0, divs, sizeof(divs));
                *currentCall.pRet = 0U;
                break;
            }

            case LL_SWI_CLKCTL_SET_DIV: {
                uint32_t CPU_DIV = currentCall.para0;
                uint32_t CPU_FRAC = currentCall.para1;
                uint32_t HCLK_DIV = currentCall.para2;
                if ((CPU_DIV < 1U) || (CPU_DIV > 1023U) ||
                    (CPU_FRAC < 18U) || (CPU_FRAC > 35U) ||
                    (HCLK_DIV < 1U) || (HCLK_DIV > 31U)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                uint32_t min_frac = (portPowerGetProfile() == PWR_PERF_HIGH) ? 20U : 30U;
                if (CPU_FRAC < min_frac) {
                    CPU_FRAC = min_frac;
                }
                if ((CPU_FRAC < 24U) && (HCLK_DIV < 2U)) {
                    HCLK_DIV = 2U;
                }
                uint32_t cur_hdiv = 2U;
                portGetCoreFreqDIV(NULL, NULL, &cur_hdiv);
                if (HCLK_DIV > cur_hdiv) setHCLKDivider(HCLK_DIV);
                setCPUDivider(CPU_DIV);
                bool ok = setCPUFracDivider(CPU_FRAC);
                if (ok && HCLK_DIV < cur_hdiv) setHCLKDivider(HCLK_DIV);
                *currentCall.pRet = ok ? 0U : UINT32_MAX;
                break;
            }

            case LL_SWI_FLASH_PAGE_READ: { /* start page, pages, buf */
                int ret = 0;
                uint32_t spage = currentCall.para0;
                uint32_t pages = currentCall.para1;
                uint8_t *buffer = (uint8_t *)currentCall.para2;

                if (pages == 0U) {
                    *currentCall.pRet = 0U;
                    break;
                }
                if ((pages > (UINT32_MAX / 2048U)) ||
                    !vmMgr_checkUserRangeValid(currentCall.para2, pages * 2048U, PERM_W)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                int total_sec = FTL_GetSectorCount();
                if ((total_sec <= FLASH_FTL_DATA_SECTOR) ||
                    (spage > (uint32_t)(total_sec - FLASH_FTL_DATA_SECTOR)) ||
                    (pages > ((uint32_t)(total_sec - FLASH_FTL_DATA_SECTOR) - spage))) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }

                LLAPI_INFO("VM Read:%lu, pages:%lu, buf:%08lx\n",
                           (unsigned long)currentCall.para0,
                           (unsigned long)currentCall.para1,
                           (unsigned long)currentCall.para2);
                while (pages > 0U) {
                    ret = FTL_ApiPage(false, FLASH_FTL_DATA_SECTOR + spage, (uint8_t *)buffer);
                    if (ret != 0) {
                        INFO("LL_SWI_FLASH_PAGE_READ FAIL:%d\n", ret);
                        break;
                    }
                    buffer += 2048U;
                    spage++;
                    pages--;
                }
                *currentCall.pRet = (uint32_t)ret;
                break;
            }

            case LL_SWI_FLASH_PAGE_WRITE: { /* start page, pages, buf */
                int ret = 0;
                uint32_t spage = currentCall.para0;
                uint32_t pages = currentCall.para1;
                const uint8_t *buffer = (const uint8_t *)currentCall.para2;

                if (pages == 0U) {
                    *currentCall.pRet = 0U;
                    break;
                }
                if ((pages > (UINT32_MAX / 2048U)) ||
                    !vmMgr_checkUserRangeValid(currentCall.para2, pages * 2048U, PERM_R)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                int total_sec = FTL_GetSectorCount();
                if ((total_sec <= FLASH_FTL_DATA_SECTOR) ||
                    (spage > (uint32_t)(total_sec - FLASH_FTL_DATA_SECTOR)) ||
                    (pages > ((uint32_t)(total_sec - FLASH_FTL_DATA_SECTOR) - spage))) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }

                LLAPI_INFO("VM Write:%lu, pages:%lu, buf:%08lx\n",
                           (unsigned long)currentCall.para0,
                           (unsigned long)currentCall.para1,
                           (unsigned long)currentCall.para2);
                while (pages > 0U) {
                    ret = FTL_ApiPage(true, FLASH_FTL_DATA_SECTOR + spage, (uint8_t *)buffer);
                    if (ret != 0) {
                        INFO("LL_SWI_FLASH_PAGE_WRITE FAIL:%d\n", ret);
                        break;
                    }
                    buffer += 2048U;
                    spage++;
                    pages--;
                }
                *currentCall.pRet = (uint32_t)ret;
                break;
            }

            case LL_SWI_FLASH_PAGE_TRIM: {
                int total_sec = FTL_GetSectorCount();
                int ret = -1;
                if ((total_sec > FLASH_FTL_DATA_SECTOR) &&
                    (currentCall.para0 < (uint32_t)(total_sec - FLASH_FTL_DATA_SECTOR))) {
                    ret = FTL_TrimSector(FLASH_FTL_DATA_SECTOR + currentCall.para0);
                }
                *currentCall.pRet = (uint32_t)ret;
                break;
            }

            case LL_SWI_FLASH_PAGE_NUM: {
                int total_sec = FTL_GetSectorCount();
                *currentCall.pRet = (total_sec > FLASH_FTL_DATA_SECTOR)
                                        ? (uint32_t)(total_sec - FLASH_FTL_DATA_SECTOR)
                                        : 0U;
                break;
            }

            case LL_SWI_FLASH_PAGE_SIZE_B:
                *currentCall.pRet = (uint32_t)FTL_GetSectorSize();
                break;

            case LL_SWI_FLASH_SYNC:
                *currentCall.pRet = (uint32_t)FTL_Sync();
                break;

            case LL_SWI_CHARGE_ENABLE: {
#if CONFIG_ENABLE_USB_CHARGING
                portChargeEnable(currentCall.para0 != 0U);
                *currentCall.pRet = 0U;
#else
                portChargeEnable(false);
                *currentCall.pRet = (currentCall.para0 != 0U) ? (uint32_t)-1 : 0U;
#endif
                break;
            }

            case LL_SWI_SLOW_DOWN_ENABLE:
                if (currentCall.para0 > 2U) {
                    *currentCall.pRet = UINT32_MAX;
                } else {
                    slowDownEnable((int)currentCall.para0);
                    *currentCall.pRet = 0U;
                }
                break;

            case LL_SWI_PWR_SPEED:
                *currentCall.pRet = portGetPWRSpeed();
                break;

            case LL_SWI_SLOW_DOWN_MINFRAC:
                setSlowDownMinCpuFrac((uint8_t)currentCall.para0);
                *currentCall.pRet = 0U;
                break;

            case LL_SWI_PWR_POWEROFF:
                *currentCall.pRet = (uint32_t)portBoardPowerOffUser();
                break;

            case LL_SWI_PWR_CLOCKLESS:
                *currentCall.pRet = (uint32_t)(
                    currentCall.para0 == LL_PWR_FORCE_SYNC_BYPASS
                        ? portBoardPowerOffForce()
                        : portBoardPowerOffClockless());
                break;

            case LL_SWI_PWR_RESET:
                *currentCall.pRet = (uint32_t)portBoardResetUser();
                break;

            case LL_SWI_MEM_PHY_INFO: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, sizeof(uint32_t), PERM_W) ||
                    !vmMgr_checkUserRangeValid(currentCall.para1, sizeof(uint32_t), PERM_W)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
                uint32_t free_bytes = 0U;
                uint32_t total_bytes = 0U;
                zram_info(&free_bytes, &total_bytes);
                memcpy((void *)currentCall.para0, &free_bytes, sizeof(free_bytes));
                memcpy((void *)currentCall.para1, &total_bytes, sizeof(total_bytes));
#if VMRAM_USE_FTL
                *currentCall.pRet = (uint32_t)ZRAM_COMPRESSED_SIZE;
#else
                *currentCall.pRet = (uint32_t)VM_RAM_SIZE_NONE_FTL;
#endif
                break;
            }

            case LL_FAST_SWI_PCM_BUFFER_PLAY: {
                if (!vmMgr_checkUserRangeValid(currentCall.para0, 16384U, PERM_R)) {
                    *currentCall.pRet = (uint32_t)-1;
                    break;
                }
#ifdef ENABLE_AUIDIOOUT
                pcm_buffer_load((void *)currentCall.para0);
#endif
                *currentCall.pRet = 0U;
                break;
            }

            case LL_FAST_SWI_GET_TIME_MS:
                *currentCall.pRet = portBoardGetTime_ms();
                break;

            case LL_FAST_SWI_RTC_GET_SEC:
                *currentCall.pRet = rtc_get_seconds();
                break;

            case LL_FAST_SWI_RTC_SET_SEC:
                rtc_set_seconds(currentCall.para0);
                *currentCall.pRet = 0U;
                break;

            default: {
                taskENTER_CRITICAL();
                if (vm_save_context_locked()) {
                    vm_jump_svc();
                }
                taskEXIT_CRITICAL();
                break;
            }
            }

            if (currentCall.task != NULL) {
                vTaskResume(currentCall.task);
            }
            taskENTER_CRITICAL();
            g_llapi_fin = true;
            taskEXIT_CRITICAL();
        }
    }
}

void LLAPI_Task(void)
{
    LLAPI_Task_thumb_entry();
}

/*
 * Fast in-place SVC handler for hot VM scheduling/IRQ primitives.
 * Runs in SVC mode with hardware IRQs masked, so any user VM memory access
 * is strictly guarded by mmu_is_user_range_mapped(); non-resident or RO pages
 * return false and fall back cleanly to LLAPI_Task (SYS mode, page-fault safe).
 */
bool __attribute__((target("arm"))) llapi_try_fast_swi_in_svc(uint32_t SWINum, uint32_t *pRegFram)
{
    if (SWINum == LL_SWI_ENABLE_IRQ) {
        vm_enable_irq = (pRegFram[2] != 0U);
        return true;
    }

    if ((vm_sys == NULL) || (xTaskGetCurrentTaskHandle() != vm_sys)) {
        return false;
    }

    if (SWINum == LL_SWI_GET_CONTEXT) {
        uint32_t addr = pRegFram[2];
        if (((addr & 3U) != 0U) ||
            !vmMgr_checkUserRangeValid(addr, VM_CONTEXT_WORDS * sizeof(uint32_t), PERM_W) ||
            !mmu_is_user_range_mapped(addr, VM_CONTEXT_WORDS * sizeof(uint32_t), true)) {
            return false;
        }
        if (context_ptr < VM_CONTEXT_WORDS) {
            pRegFram[2] = (uint32_t)-1;
            return true;
        }
        context_ptr -= VM_CONTEXT_WORDS;
        memcpy((void *)addr, (const void *)&vm_saved_context[context_ptr],
               VM_CONTEXT_WORDS * sizeof(uint32_t));
        pRegFram[2] = 0U;
        return true;
    }

    if ((SWINum == LL_SWI_RESTORE_CONTEXT) || (SWINum == LL_SWI_SET_CONTEXT)) {
        /* Copy arguments before overwriting pRegFram[1..17]. */
        uint32_t addr = pRegFram[2];
        uint32_t en_irq = pRegFram[3];
        if (((addr & 3U) != 0U) ||
            !vmMgr_checkUserRangeValid(addr, VM_CONTEXT_WORDS * sizeof(uint32_t), PERM_R) ||
            !mmu_is_user_range_mapped(addr, VM_CONTEXT_WORDS * sizeof(uint32_t), false)) {
            return false;
        }
        memcpy(&pRegFram[1], (const void *)addr, VM_CONTEXT_WORDS * sizeof(uint32_t));
        /* Enforce User mode (0x10) and preserve only N,Z,C,V and T bits. */
        pRegFram[1] = (pRegFram[1] & 0xF0000020U) | 0x10U;
        isSaved = false;
        vm_enable_irq = (en_irq != 0U);
        if (SWINum == LL_SWI_RESTORE_CONTEXT) {
            vm_in_exception = false;
            curExp = 0U;
        }
        return true;
    }

    if ((SWINum == 0U) || ((SWINum >> 8) == 0xACU)) {
        if ((vm_svc_vector_address == 0U) ||
            ((context_ptr + VM_CONTEXT_WORDS) > VM_SAVED_CONTEXT_WORDS)) {
            return false;
        }
        memcpy((uint32_t *)&vm_saved_context[context_ptr], &pRegFram[1],
               VM_CONTEXT_WORDS * sizeof(uint32_t));
        context_ptr += VM_CONTEXT_WORDS;
        isSaved = true;
        curExp = EXCEPTION_SWI;
        vm_in_exception = true;
        pRegFram[1] = 0x10U;
        pRegFram[15] = vm_svc_stack_address;
        pRegFram[17] = vm_svc_vector_address;
        return true;
    }

    return false;
}
