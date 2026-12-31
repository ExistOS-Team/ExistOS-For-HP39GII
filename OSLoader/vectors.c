#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include "SystemConfig.h"
#include "debug.h"
#include "interrupt_up.h"
#include "portmacro.h"

#include "mmu.h"
#include "vmMgr.h"

#include "board_up.h"
#include "keyboard_up.h"
#include "llapi.h"
#include "llapi_code.h"
#include "regsrtc.h"
#include "rtc_up.h"

_Static_assert(portCONTEXT_FRAME_SIZE == (18U * 4U * 4U),
               "portCONTEXT_FRAME_SIZE must match 4 x 18-word frames in boot_asm.S");

/*
 * Exception vector entry stubs (arm_vector_swi, arm_vector_irq, arm_vector_dab,
 * arm_vector_pab, arm_vector_und, arm_vector_fiq) live in pure ARM assembly in
 * OSLoader/boot/core/boot_asm.S and invoke the pure C handlers below with
 * an 8-byte aligned exception stack.
 *
 * pRegFram layout (18 words):
 *   [0]      = ulCriticalNesting
 *   [1]      = SPSR
 *   [2..16]  = R0..R14 (USR/SYS)
 *   [17]     = ret_PC (restored via SUBS PC, LR, #4)
 */

uint32_t faultAddress = 0U;
uint32_t FSR = 0U;
volatile uint32_t swapping = 0U;

uint32_t vm_temp_storage[16] __attribute__((section(".cached_bss.vm_temp_storage")));

extern TaskHandle_t pSysTask;
extern volatile uint32_t g_latest_key_status;
extern volatile int32_t g_core_temp;
extern volatile bool g_temp_requested;
extern volatile uint32_t g_batt_volt;
extern volatile uint32_t g_core_cur_freq_mhz;
extern bool g_chargeEnable;

#ifdef ENABLE_AUIDIOOUT
bool is_pcm_buffer_idle(void);
#endif

static void __attribute__((target("thumb"), noinline)) enqueue_llapi_from_swi(uint32_t SWINum, uint32_t *pRegFram)
{
    BaseType_t SwitchContext = pdFALSE;
    LLAPI_CallInfo_t currentCall;

    if (LLAPI_Queue == NULL) {
        pRegFram[2] = (uint32_t)-1;
        vTaskSwitchContext();
        return;
    }

    currentCall.task = xTaskGetCurrentTaskHandle();
    currentCall.SWINum = SWINum;
    currentCall.para0 = pRegFram[0 + 2];
    currentCall.para1 = pRegFram[1 + 2];
    currentCall.para2 = pRegFram[2 + 2];
    currentCall.para3 = pRegFram[3 + 2];
    currentCall.sp = pRegFram[13 + 2];
    currentCall.pRet = &pRegFram[0 + 2];

    if (xQueueSendFromISR(LLAPI_Queue, &currentCall, &SwitchContext) != pdTRUE) {
        pRegFram[2] = (uint32_t)-1;
    }

    /* Always switch so higher-priority LLAPI_Task handles the call before caller resumes. */
    vTaskSwitchContext();
}

void arm_do_swi(uint32_t *pRegFram)
{
    uint32_t spsr = pRegFram[1];
    uint32_t ret_pc = pRegFram[17];
    uint32_t SWINum;

    /* Decode SWI comment for both ARM (32-bit SWI) and Thumb (16-bit SWI) callers.
     * arm_vector_swi added +4 to LR_svc:
     *   - ARM caller:   LR_svc = swi_pc + 4 => ret_pc = swi_pc + 8 => opcode at (ret_pc - 8)
     *   - Thumb caller: LR_svc = swi_pc + 2 => ret_pc = swi_pc + 6 => opcode at (ret_pc - 6)
     */
    if ((spsr & 0x20U) != 0U) {
        SWINum = (uint32_t)(*((const uint16_t *)(ret_pc - 6U)) & 0x00FFU);
    } else {
        SWINum = (*((const uint32_t *)(ret_pc - 8U))) & 0x00FFFFFFU;
    }

    switch (SWINum >> 8) {
    case 0xEFU:
        switch (SWINum) {
        case LL_FAST_SWI_GET_STVAL: {
            uint32_t idx = pRegFram[0 + 2];
            if (idx < 16U) {
                pRegFram[0 + 2] = vm_temp_storage[idx];
            } else {
                pRegFram[0 + 2] = 0U;
            }
            break;
        }

        case LL_FAST_SWI_SET_STVAL: {
            uint32_t idx = pRegFram[0 + 2];
            if (idx < 16U) {
                vm_temp_storage[idx] = pRegFram[1 + 2];
            }
            pRegFram[0 + 2] = 0U;
            break;
        }

        case LL_FAST_SWI_GET_TIME_US:
            pRegFram[0 + 2] = portBoardGetTime_us();
            break;

        case LL_FAST_SWI_GET_TIME_MS:
            /* System timeouts must advance even if the RTC block froze
             * without asserting CLKGATE. System only runs after scheduling. */
            pRegFram[0 + 2] = xTaskGetTickCountFromISR() * portTICK_PERIOD_MS;
            break;

        case LL_FAST_SWI_VM_SLEEP_MS:
            vTaskDelayInSWI(pdMS_TO_TICKS(pRegFram[0 + 2]));
            pRegFram[0 + 2] = 0U;
            vTaskSwitchContext();
            break;

        case LL_FAST_SWI_CHECK_KEY:
            pRegFram[0 + 2] = g_latest_key_status;
            break;

        case LL_FAST_SWI_POP_KEY:
            pRegFram[0 + 2] = key_vm_fifo_pop();
            break;

        case LL_FAST_SWI_IS_KEY_DOWN:
            pRegFram[0 + 2] = key_vm_is_down(pRegFram[0 + 2]) ? 1U : 0U;
            break;

        case LL_FAST_SWI_PWR_VOLTAGE:
            pRegFram[0 + 2] = g_batt_volt;
            break;

        case LL_FAST_SWI_CORE_TEMP:
            g_temp_requested = true;
            pRegFram[0 + 2] = (uint32_t)g_core_temp;
            break;

        case LL_FAST_SWI_SYSTEM_IDLE:
            /* Sleep up to the next VM timer tick (capped at 10 ms) so OSLoader Idle runs WFI
             * without 1 kHz idle bounce; LLIRQ_task wakes pSysTask via xTaskAbortDelay. */
            vTaskDelayInSWI(llapi_idle_sleep_ticks());
            pRegFram[0 + 2] = 0U;
            vTaskSwitchContext();
            break;

        case LL_FAST_SWI_CORE_CUR_FREQ:
            pRegFram[0 + 2] = g_core_cur_freq_mhz;
            break;

        case LL_FAST_SWI_GET_CHARGE_STATUS:
            pRegFram[0 + 2] = g_chargeEnable ? 1U : 0U;
            break;

        case LL_FAST_SWI_PWR_SUPPLY:
            pRegFram[0 + 2] = portPowerBatterySupported() ? LL_PWR_SUPPLY_CONFIRMED_5V : 0U;
            break;

        case LL_FAST_SWI_RTC_GET_SEC:
            pRegFram[0 + 2] = rtc_get_seconds();
            break;

        case LL_FAST_SWI_RTC_PRE:
            pRegFram[0 + 2] = rtc_boot_diag;
            break;
        case LL_FAST_SWI_RTC_DIAG:
            pRegFram[0 + 2] = rtc_diag();
            break;

        case LL_FAST_SWI_RTC_SET_SEC:
            /* Keep all analog write waits outside IRQ-masked SVC. */
            enqueue_llapi_from_swi(SWINum, pRegFram);
            break;

        case LL_FAST_SWI_MEM_COMPRATE: {
            extern uint32_t mem_cr_bits;
            pRegFram[0 + 2] = mem_cr_bits;
            break;
        }

        case LL_FAST_SWI_MEM_SWAP_SIZE: {
#if SEPARATE_VMM_CACHE
            extern bool mem_swap_enable;
            pRegFram[0 + 2] = mem_swap_enable ? (uint32_t)VM_RAM_SIZE : 0U;
#else
            pRegFram[0 + 2] = (uint32_t)VM_RAM_SIZE;
#endif
            break;
        }

        case LL_FAST_SWI_MEM_ENABLE_SWAP: {
#if SEPARATE_VMM_CACHE
            extern bool mem_swap_enable;
            mem_swap_enable = (pRegFram[0 + 2] != 0U);
#endif
            pRegFram[0 + 2] = 0U;
            break;
        }

        case LL_FAST_SWI_PCM_BUFFER_IS_IDLE:
            pRegFram[0 + 2] = 1U;
#ifdef ENABLE_AUIDIOOUT
            pRegFram[0 + 2] = is_pcm_buffer_idle() ? 1U : 0U;
#endif
            break;

        case LL_FAST_SWI_PCM_BUFFER_PLAY:
            /* Forward to LLAPI_Task (SYS mode, IRQs enabled) so user pointer validation
             * via vmMgr_checkUserRangeValid() and 16 KB copy from VM RAM are page-fault safe. */
            enqueue_llapi_from_swi(SWINum, pRegFram);
            break;

        default:
            pRegFram[0 + 2] = (uint32_t)-1;
            break;
        }
        break;

    case 0xACU:
    case 0x00U:
    case 0xEEU:
        if (!llapi_try_fast_swi_in_svc(SWINum, pRegFram)) {
            enqueue_llapi_from_swi(SWINum, pRegFram);
        }
        break;

    default:
        /* Includes FreeRTOS portYIELD() (SWI 0xECFE) */
        vTaskSwitchContext();
        break;
    }
}

void arm_do_dab(uint32_t *pRegFram)
{
    uint32_t far_val;
    uint32_t fsr_val;

    __asm volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(far_val));
    __asm volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(fsr_val));

    faultAddress = far_val;
    FSR = fsr_val;

    if (PageFaultQueue == NULL) {
        while (1) {
        }
    }

    pageFaultInfo_t FaultInfo;
    FaultInfo.FaultTask = xTaskGetCurrentTaskHandle();
    FaultInfo.FaultMemAddr = far_val;
    FaultInfo.FaultPC = pRegFram[17] - 4U;

    switch (fsr_val & 0x0FU) {
    case 0x1U:
    case 0x3U:
        FaultInfo.FSR = FSR_DATA_UNALIGN;
        break;
    case 0x5U:
    case 0x7U:
        FaultInfo.FSR = FSR_DATA_ACCESS_UNMAP_DAB;
        break;
    case 0xDU:
    case 0xFU:
        FaultInfo.FSR = FSR_DATA_WR_RDONLY;
        break;
    default:
        FaultInfo.FSR = FSR_UNKNOWN;
        break;
    }

    if (FaultInfo.FaultTask == pSysTask) {
#if defined(HP39_ABT_SOFT)
        /* Only a normal System user instruction may take the bounded path.
         * The assembly entry has already saved its register frame; returning
         * retries through the ordinary arm_restore_context. */
        if (pSysTask && pRegFram[0]==0U && (pRegFram[1]&0x9fU)==0x10U) {
            uint32_t status=fsr_val;
            if ((status&15U)==7U && vm_try_abt_vrom(FaultInfo.FaultMemAddr))
                return;
        }
#endif
        g_vm_in_pagefault = true;
    }

    BaseType_t SwitchContext = pdFALSE;
    if (xQueueSendFromISR(PageFaultQueue, &FaultInfo, &SwitchContext) == pdTRUE) {
        if (SwitchContext != pdFALSE) {
            vTaskSwitchContext();
        }
    } else {
        /* Queue full: yield so vVMMgrSvc can drain pending page faults */
        vTaskSwitchContext();
    }
}

void arm_do_pab(uint32_t *pRegFram)
{
    if (PageFaultQueue == NULL) {
        while (1) {
        }
    }

    pageFaultInfo_t FaultInfo;
    FaultInfo.FaultTask = xTaskGetCurrentTaskHandle();
    FaultInfo.FaultPC = pRegFram[17] - 4U;
    FaultInfo.FaultMemAddr = FaultInfo.FaultPC;
    FaultInfo.FSR = FSR_DATA_ACCESS_UNMAP_PAB;

    if (FaultInfo.FaultTask == pSysTask) {
#if defined(HP39_ABT_SOFT)
        /* Only a normal System user instruction may take the bounded path.
         * The assembly entry has already saved its register frame; returning
         * retries through the ordinary arm_restore_context. */
        if (pSysTask && pRegFram[0]==0U && (pRegFram[1]&0x9fU)==0x10U) {
            uint32_t status;
            __asm__ volatile("mrc p15,0,%0,c5,c0,1" : "=r"(status));
            if ((status&15U)==7U && vm_try_abt_vrom(FaultInfo.FaultMemAddr))
                return;
        }
#endif
        g_vm_in_pagefault = true;
    }

    BaseType_t SwitchContext = pdFALSE;
    if (xQueueSendFromISR(PageFaultQueue, &FaultInfo, &SwitchContext) == pdTRUE) {
        if (SwitchContext != pdFALSE) {
            vTaskSwitchContext();
        }
    } else {
        vTaskSwitchContext();
    }
}

/* Keep the rare UND slow path compact; the exception entry/return remains A32. */
void __attribute__((target("thumb"))) arm_do_und(uint32_t *pRegFram)
{
    /* Never call printf(), VM_Unconscious(), or vTaskSuspend() from UND exception mode.
     * Defer fault reporting and task suspension cleanly to vVMMgrSvc via PageFaultQueue. */
    if (PageFaultQueue == NULL) {
        while (1) {
        }
    }

    pageFaultInfo_t FaultInfo;
    FaultInfo.FaultTask = xTaskGetCurrentTaskHandle();
    FaultInfo.FaultPC = pRegFram[17] - 4U;
    FaultInfo.FaultMemAddr = FaultInfo.FaultPC;
    FaultInfo.FSR = FSR_UNDEF_INST;

    if (FaultInfo.FaultTask == pSysTask) {
        g_vm_in_pagefault = true;
    }

    BaseType_t SwitchContext = pdFALSE;
    (void)xQueueSendFromISR(PageFaultQueue, &FaultInfo, &SwitchContext);
    vTaskSwitchContext();
}
