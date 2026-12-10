#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "llapi_code.h"
#include "sys_llapi.h"

#include "VROMLoader.h"
#include "SystemUI.h"

volatile uint32_t Timer_Count = 0;

extern volatile uint32_t g_key;
extern volatile uint32_t g_ket_press;

extern volatile void *volatile pxCurrentTCB;
extern volatile uint32_t ulCriticalNesting;

/* Exact context frame size on each task stack:
 *   word 0     : ulCriticalNesting
 *   word 1     : SPSR
 *   words 2..16: R0..R14
 *   word 17    : ret_PC (address + 4, restored via SUBS PC, LR, #4)
 * Total = 18 words = 72 bytes (8-byte aligned).
 */
#define SYS_CONTEXT_REGS_WORDS  (17U)
#define SYS_CONTEXT_FRAME_WORDS (18U)

/* Trampoline executed in normal task context to safely delete exiting app task
 * without issuing a nested SWI 0 inside SysSWI_Handler. */
static void vAppExitTrampoline(void) {
    vTaskDelete(NULL);
    for (;;) {
        ll_system_idle();
    }
}

void SysIRQ_Handler(uint32_t IRQNum, uint32_t par1, uint32_t par2, uint32_t par3) {
    uint32_t saved_ctx[SYS_CONTEXT_REGS_WORDS];
    (void)par3;

    ll_get_context((uint32_t)saved_ctx);

    uint32_t *cur_task_sp = (uint32_t *)saved_ctx[1 + 13];
    cur_task_sp -= SYS_CONTEXT_REGS_WORDS;
    memcpy(cur_task_sp, saved_ctx, SYS_CONTEXT_REGS_WORDS * sizeof(uint32_t));
    cur_task_sp--;
    *cur_task_sp = ulCriticalNesting;
    ((volatile uint32_t *)pxCurrentTCB)[0] = (uint32_t)cur_task_sp;

    switch (IRQNum) {
    case LL_IRQ_TIMER:
        Timer_Count++;
        if (xTaskIncrementTick() != pdFALSE) {
            vTaskSwitchContext();
        }
        break;

    case LL_IRQ_KEYBOARD:
        g_key = par1;
        g_ket_press = par2;
        break;

    case LL_IRQ_MMU:
        (void)VROMIRQLoad(par1);
        break;

    default:
        break;
    }

    cur_task_sp = (uint32_t *)(((volatile uint32_t *)pxCurrentTCB)[0]);
    ((volatile uint32_t *)pxCurrentTCB)[0] += SYS_CONTEXT_FRAME_WORDS * sizeof(uint32_t);
    ulCriticalNesting = *cur_task_sp;
    cur_task_sp++;

    ll_set_tmp_storage_val(0, ulCriticalNesting);
    ll_restore_context((uint32_t)cur_task_sp, ulCriticalNesting == 0U);

    for (;;) {
        ll_system_idle();
    }
}

void SysSWI_Handler(void) {
    uint32_t saved_ctx[SYS_CONTEXT_REGS_WORDS];

    ll_get_context((uint32_t)saved_ctx);

    uint32_t *cur_task_sp = (uint32_t *)saved_ctx[1 + 13];
    cur_task_sp -= SYS_CONTEXT_REGS_WORDS;
    memcpy(cur_task_sp, saved_ctx, SYS_CONTEXT_REGS_WORDS * sizeof(uint32_t));
    cur_task_sp--;
    *cur_task_sp = ulCriticalNesting;
    ((volatile uint32_t *)pxCurrentTCB)[0] = (uint32_t)cur_task_sp;

    uint32_t spsr = saved_ctx[0];
    uint32_t ret_pc = saved_ctx[1 + 15];
    uint32_t cur_task_opcode;
    if ((spsr & 0x20U) != 0U) {
        /* Thumb mode: 16-bit SWI instruction at (ret_pc - 6) */
        cur_task_opcode = (uint32_t)(*((const uint16_t *)(ret_pc - 6U))) & 0xFFU;
    } else {
        /* ARM mode: 32-bit SWI instruction at (ret_pc - 8) */
        cur_task_opcode = (*((const uint32_t *)(ret_pc - 8U))) & 0x00FFFFFFU;
    }

    switch (cur_task_opcode) {
    case 0:
        vTaskSwitchContext();
        break;

    case SYS_APP_EXIT: {
        /* Redirect saved task context to run vTaskDelete(NULL) in task mode */
        uint32_t tramp = (uint32_t)vAppExitTrampoline;
        if ((tramp & 1U) != 0U) {
            cur_task_sp[1] |= 0x20U;  /* Thumb mode */
            cur_task_sp[1 + 16] = (tramp & ~1U) + 4U;
        } else {
            cur_task_sp[1] &= ~0x20U; /* ARM mode */
            cur_task_sp[1 + 16] = tramp + 4U;
        }
        cur_task_sp[0] = 0U;      /* Ensure IRQs enabled when trampoline runs */
        break;
    }

    case SYS_APP_SLEEP_MS:
        break;

    default:
        break;
    }

    cur_task_sp = (uint32_t *)(((volatile uint32_t *)pxCurrentTCB)[0]);
    ((volatile uint32_t *)pxCurrentTCB)[0] += SYS_CONTEXT_FRAME_WORDS * sizeof(uint32_t);
    ulCriticalNesting = *cur_task_sp;
    cur_task_sp++;

    ll_set_tmp_storage_val(0, ulCriticalNesting);
    ll_restore_context((uint32_t)cur_task_sp, ulCriticalNesting == 0U);

    for (;;) {
        ll_system_idle();
    }
}
