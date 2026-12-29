/*
 * Pure ARM926EJ-S exception vector table, reset startup (_boot),
 * and exception context save/restore entry stubs for ExistOS OSLoader.
 *
 * All exception stubs preserve the exact 18-word TCB REGFrame layout:
 *   word  0 ([+0]):  ulCriticalNesting
 *   word  1 ([+4]):  SPSR
 *   word  2 ([+8]):  R0
 *   ...
 *   word 15 ([+60]): R13 (USR/SYS SP)
 *   word 16 ([+64]): R14 (USR/SYS LR)
 *   word 17 ([+68]): ret_PC (restored via SUBS PC, LR, #4)
 *
 * TCB_t layout (see OSLoader/Scheduler/tasks.c, portCONTEXT_REGS_IN_TCB == 1):
 *   [tcb + 0]: pxTopOfStack
 *   [tcb + 4]: pxTopOfREGFrameStack
 *   [tcb + 8]: REGFrame[72] (4 nested 18-word frames = 288 bytes)
 */

#include "SystemConfig.h"

#define ARM_MODE_USR        0x10
#define ARM_MODE_FIQ        0x11
#define ARM_MODE_IRQ        0x12
#define ARM_MODE_SVC        0x13
#define ARM_MODE_ABT        0x17
#define ARM_MODE_UND        0x1B
#define ARM_MODE_SYS        0x1F
#define ARM_IRQ_FIQ_MASK    0xC0

#define TCB_OFF_TOP_STACK   0
#define TCB_OFF_REGFRAME_SP 4
#define TCB_OFF_REGFRAME    8
#define CTX_FRAME_BYTES     72      /* 18 words * 4 bytes */
#define CTX_TOTAL_BYTES     288     /* 4 nested frames * 72 bytes (portCONTEXT_FRAME_SIZE) */

    .syntax unified
    .arm

/* --------------------------------------------------------------------------
 * Exception vector table placed at 0x00000000 (.init section)
 * -------------------------------------------------------------------------- */
    .section .init, "ax", %progbits
    .align 2
    .global _init
    .type _init, %function
_init:
    ldr     pc, .Lvec_reset
    ldr     pc, .Lvec_und
    ldr     pc, .Lvec_swi
    ldr     pc, .Lvec_pab
    ldr     pc, .Lvec_dab
    ldr     pc, .Lvec_rsvd
    ldr     pc, .Lvec_irq
    ldr     pc, .Lvec_fiq

.Lvec_reset:    .word   _boot
.Lvec_und:      .word   arm_vector_und
.Lvec_swi:      .word   arm_vector_swi
.Lvec_pab:      .word   arm_vector_pab
.Lvec_dab:      .word   arm_vector_dab
.Lvec_rsvd:     .word   _boot
.Lvec_irq:      .word   arm_vector_irq
.Lvec_fiq:      .word   arm_vector_fiq

    .global bootTimes
bootTimes:
    .word   -1

    .size _init, . - _init

/* --------------------------------------------------------------------------
 * Reset startup routine (_boot)
 * -------------------------------------------------------------------------- */
    .section .text._boot, "ax", %progbits
    .align 2
    .global _boot
    .type _boot, %function
_boot:
    /* 1. Enter SVC mode with IRQ and FIQ masked */
    mrs     r0, cpsr
    bic     r0, r0, #0x1F
    orr     r0, r0, #(ARM_MODE_SVC | ARM_IRQ_FIQ_MASK)
    msr     cpsr_c, r0

    /* 2. Clean and invalidate ARM926EJ-S D-cache before disabling caches/MMU */
1:
    mrc     p15, 0, r15, c7, c14, 3     /* Test, clean, and invalidate D-cache line */
    bne     1b

    /* 3. Drain write buffer */
    mov     r0, #0
    mcr     p15, 0, r0, c7, c10, 4      /* Drain write buffer */

    /* 4. Invalidate I-cache and unified TLB */
    mcr     p15, 0, r0, c7, c5, 0       /* Invalidate I-cache */
    mcr     p15, 0, r0, c8, c7, 0       /* Invalidate TLB */

    /* 5. Clear M (bit 0), C (bit 2), I (bit 12), V (bit 13) in CP15 c1 (SCTLR) */
    mrc     p15, 0, r0, c1, c0, 0
    bic     r0, r0, #0x0005             /* Clear M and C */
    bic     r0, r0, #0x3000             /* Clear I and V (low vectors at 0x00000000) */
    mcr     p15, 0, r0, c1, c0, 0
    nop
    nop

    /* 6. Set up all 6 CPU mode stacks (8-byte aligned, full-descending, IRQs masked) */
    msr     cpsr_c, #(ARM_MODE_ABT | ARM_IRQ_FIQ_MASK)
    ldr     sp, =ABT_STACK_ADDR
    bic     sp, sp, #7

    msr     cpsr_c, #(ARM_MODE_UND | ARM_IRQ_FIQ_MASK)
    ldr     sp, =UND_STACK_ADDR
    bic     sp, sp, #7

    msr     cpsr_c, #(ARM_MODE_FIQ | ARM_IRQ_FIQ_MASK)
    ldr     sp, =FIQ_STACK_ADDR
    bic     sp, sp, #7

    msr     cpsr_c, #(ARM_MODE_IRQ | ARM_IRQ_FIQ_MASK)
    ldr     sp, =IRQ_STACK_ADDR
    bic     sp, sp, #7

    msr     cpsr_c, #(ARM_MODE_SYS | ARM_IRQ_FIQ_MASK)
    ldr     sp, =SYS_STACK_ADDR
    bic     sp, sp, #7

    msr     cpsr_c, #(ARM_MODE_SVC | ARM_IRQ_FIQ_MASK)
    ldr     sp, =SVC_STACK_ADDR
    bic     sp, sp, #7

    /* 7. Zero .bss (__bss_start .. __bss_end) */
    ldr     r0, =__bss_start
    ldr     r1, =__bss_end
    /* The reset entry has no caller. Clear backwards from the page-aligned
     * end in 32-byte bursts. The head may be only word aligned. */
    mov     r2, #0
    mov     r3, #0
    mov     r4, #0
    mov     r5, #0
    mov     r6, #0
    mov     r7, #0
    mov     r8, #0
    mov     r9, #0
    /* Preserve the cold scrub, including EDB scratch. Amortize branch
     * overhead over eight stores while SRAM is still uncached. */
    add     r10, r0, #256
1:
    cmp     r1, r10
    blo     3f
    .rept 8
    stmdb   r1!, {r2-r9}
    .endr
    b       1b
3:
    add     r10, r0, #32
2:
    cmp     r1, r10
    stmdbhs r1!, {r2-r9}
    bhs     2b
4:
    cmp     r0, r1
    strlo   r2, [r0], #4
    blo     4b

    /* 8. Increment persistent boot counter */
    ldr     r0, =bootTimes
    ldr     r1, [r0]
    add     r1, r1, #1
    str     r1, [r0]

    /* 9. Jump to C _startup() in SVC mode with 8-byte aligned stack */
    bl      _startup

    /* _startup() must never return */
3:
    b       3b

    .ltorg
    .size _boot, . - _boot

/* --------------------------------------------------------------------------
 * Exception context save macro (pure ARM, full-descending stack, bounds-checked)
 *
 * Precondition:
 *   - Exception mode (SVC/IRQ/ABT/UND) with IRQ masked.
 *   - LR_exc holds the adjusted return PC (ret_PC such that SUBS PC, LR, #4 returns).
 * Postcondition:
 *   - 18-word context frame stored in pxCurrentTCB->REGFrame.
 *   - pxCurrentTCB->pxTopOfREGFrameStack incremented by 72 bytes.
 *   - pxCurrentTCB->pxTopOfStack updated to saved R13_usr.
 *   - r9 holds pointer to the newly pushed 18-word frame (pRegFram).
 *   - Exception SP is restored to its entry value.
 * -------------------------------------------------------------------------- */
.macro SAVE_CONTEXT_TO_TCB
    /* Reserve 72-byte (18-word, 8-byte aligned) scratch frame strictly below SP */
    sub     sp, sp, #CTX_FRAME_BYTES

    /* Save ret_PC and User/System R0..R14 before modifying any unbanked register */
    str     lr, [sp, #68]               /* frame[17] = ret_PC */
    add     lr, sp, #8                  /* lr_exc = &frame[2] (R0 slot) */
    stmia   lr, {r0-r14}^               /* frame[2..16] = R0..R12, SP_usr, LR_usr */

    /* Save SPSR and ulCriticalNesting */
    mrs     r0, spsr
    str     r0, [sp, #4]                /* frame[1] = SPSR */
    ldr     r1, =ulCriticalNesting
    ldr     r0, [r1]
    str     r0, [sp, #0]                /* frame[0] = ulCriticalNesting */

    /* Validate pxCurrentTCB and REGFrame stack bounds before writing */
    ldr     r4, =pxCurrentTCB
    ldr     r4, [r4]
    cmp     r4, #0
    beq     .Lctx_corrupt_halt

    ldr     r5, [r4, #TCB_OFF_REGFRAME_SP]
    tst     r5, #3
    bne     .Lctx_corrupt_halt

    add     r6, r4, #TCB_OFF_REGFRAME   /* r6 = &pxCurrentTCB->REGFrame[0] */
    cmp     r5, r6
    blo     .Lctx_corrupt_halt          /* Underflow / corrupt pointer */

    add     r7, r5, #CTX_FRAME_BYTES    /* r7 = new pxTopOfREGFrameStack */
    add     r8, r6, #CTX_TOTAL_BYTES    /* r8 = &REGFrame[0] + portCONTEXT_FRAME_SIZE */
    cmp     r7, r8
    bhi     .Lctx_corrupt_halt          /* Overflow into xStateListItem */

    /* Copy 18-word frame from exception scratch [sp] into TCB REGFrame [r5] */
    mov     r9, r5                      /* r9 = pRegFram (callee-saved) */
    mov     r0, sp
    mov     r1, r5
    ldmia   r0!, {r2, r3, r6, r8, r10, r11, r12, lr}
    stmia   r1!, {r2, r3, r6, r8, r10, r11, r12, lr}
    ldmia   r0!, {r2, r3, r6, r8, r10, r11, r12, lr}
    stmia   r1!, {r2, r3, r6, r8, r10, r11, r12, lr}
    ldmia   r0!, {r2, r3}
    stmia   r1!, {r2, r3}

    /* Update TCB->pxTopOfREGFrameStack and TCB->pxTopOfStack (R13_usr) */
    str     r7, [r4, #TCB_OFF_REGFRAME_SP]
    ldr     r0, [r9, #60]
    str     r0, [r4, #TCB_OFF_TOP_STACK]

    /* Reclaim temporary 72-byte scratch frame */
    add     sp, sp, #CTX_FRAME_BYTES
.endm

/* --------------------------------------------------------------------------
 * Exception vector entry stubs (.text.vectors)
 * -------------------------------------------------------------------------- */
    .section .text.vectors, "ax", %progbits
    .align 2

/* SWI: ARM LR_svc = swi_pc+4, Thumb LR_svc = swi_pc+2.
 * Adding +4 gives ret_PC = next_instr+4 so SUBS PC, LR, #4 returns to next_instr. */
    .global arm_vector_swi
    .type arm_vector_swi, %function
arm_vector_swi:
    add     lr, lr, #4
    SAVE_CONTEXT_TO_TCB

    mov     r4, sp
    bic     sp, sp, #7                  /* AAPCS 8-byte stack alignment */
    mov     r0, r9                      /* arg0 = pRegFram */
    bl      arm_do_swi
    mov     sp, r4
    b       arm_restore_context
    .size arm_vector_swi, . - arm_vector_swi

/* IRQ: LR_irq = next_instr+4 (both ARM and Thumb). */
    .global arm_vector_irq
    .type arm_vector_irq, %function
arm_vector_irq:
    SAVE_CONTEXT_TO_TCB

    mov     r4, sp
    bic     sp, sp, #7                  /* AAPCS 8-byte stack alignment */
    bl      up_isr
    mov     sp, r4
    b       arm_restore_context
    .size arm_vector_irq, . - arm_vector_irq

/* Data Abort: LR_abt = fault_pc+8. Subtract 4 so ret_PC = fault_pc+4 (re-executes fault_pc). */
    .global arm_vector_dab
    .type arm_vector_dab, %function
arm_vector_dab:
    sub     lr, lr, #4
    SAVE_CONTEXT_TO_TCB

    mov     r4, sp
    bic     sp, sp, #7                  /* AAPCS 8-byte stack alignment */
    mov     r0, r9                      /* arg0 = pRegFram */
    bl      arm_do_dab
    mov     sp, r4
    b       arm_restore_context
    .size arm_vector_dab, . - arm_vector_dab

/* Prefetch Abort: LR_abt = fault_pc+4 (re-executes fault_pc on SUBS PC, LR, #4). */
    .global arm_vector_pab
    .type arm_vector_pab, %function
arm_vector_pab:
    SAVE_CONTEXT_TO_TCB

    mov     r4, sp
    bic     sp, sp, #7                  /* AAPCS 8-byte stack alignment */
    mov     r0, r9                      /* arg0 = pRegFram */
    bl      arm_do_pab
    mov     sp, r4
    b       arm_restore_context
    .size arm_vector_pab, . - arm_vector_pab

/* Undefined Instruction: ARM LR_und = fault_pc+4, Thumb LR_und = fault_pc+2.
 * Normalize Thumb ret_PC to fault_pc+4 after saving context so frame[17]-4 == fault_pc. */
    .global arm_vector_und
    .type arm_vector_und, %function
arm_vector_und:
    SAVE_CONTEXT_TO_TCB

    ldr     r0, [r9, #4]                /* r0 = SPSR */
    tst     r0, #0x20                   /* Thumb state bit T? */
    ldrne   r1, [r9, #68]               /* r1 = frame[17] (ret_PC) */
    addne   r1, r1, #2                  /* Normalize Thumb fault_pc+2 -> fault_pc+4 */
    strne   r1, [r9, #68]

    mov     r4, sp
    bic     sp, sp, #7                  /* AAPCS 8-byte stack alignment */
    mov     r0, r9                      /* arg0 = pRegFram */
    bl      arm_do_und
    mov     sp, r4
    b       arm_restore_context
    .size arm_vector_und, . - arm_vector_und

/* FIQ: Unsupported on HP39gII; mask IRQ/FIQ and halt safely without calling C/printf. */
    .global arm_vector_fiq
    .type arm_vector_fiq, %function
arm_vector_fiq:
    mrs     r0, cpsr
    orr     r0, r0, #ARM_IRQ_FIQ_MASK
    msr     cpsr_c, r0
.Lfiq_halt:
    b       .Lfiq_halt
    .size arm_vector_fiq, . - arm_vector_fiq

/* --------------------------------------------------------------------------
 * Shared context restore routine (bounds-checked, with mandatory ARM926EJ-S NOP)
 * -------------------------------------------------------------------------- */
    .global arm_restore_context
    .type arm_restore_context, %function
arm_restore_context:
    ldr     r0, =pxCurrentTCB
    ldr     r0, [r0]
    cmp     r0, #0
    beq     .Lctx_corrupt_halt

    add     r3, r0, #TCB_OFF_REGFRAME_SP
    ldr     r1, [r3]                    /* r1 = pxTopOfREGFrameStack */
    tst     r1, #3
    bne     .Lctx_corrupt_halt

    /* Validate bounds: (&REGFrame[0] + 72) <= r1 <= (&REGFrame[0] + 288) */
    add     r2, r0, #(TCB_OFF_REGFRAME + CTX_FRAME_BYTES)
    cmp     r1, r2
    blo     .Lctx_corrupt_halt
    add     r2, r0, #(TCB_OFF_REGFRAME + CTX_TOTAL_BYTES)
    cmp     r1, r2
    bhi     .Lctx_corrupt_halt

    /* Pop 18-word frame from TCB REGFrame stack */
    sub     r0, r1, #CTX_FRAME_BYTES    /* r0 = &frame[0] (ulCriticalNesting) */
    str     r0, [r3]

    /* Restore ulCriticalNesting */
    ldr     r2, =ulCriticalNesting
    ldr     r1, [r0], #4                /* r1 = frame[0], r0 = &frame[1] (SPSR) */
    str     r1, [r2]

    /* Restore SPSR (all fields: flags, status, extension, control) */
    ldr     r1, [r0], #4                /* r1 = frame[1], r0 = &frame[2] (R0) */
    msr     spsr_cxsf, r1

    /* Load User/System R0..R14 from [lr + 0 .. lr + 56] */
    mov     lr, r0
    ldmia   lr, {r0-r14}^
    nop                                 /* Mandatory ARM926EJ-S barrier after LDM {..}^ */

    /* Load ret_PC from frame[17] ([lr + 60]) into banked LR_exc and return */
    ldr     lr, [lr, #60]
    subs    pc, lr, #4

.Lctx_corrupt_halt:
    mrs     r0, cpsr
    orr     r0, r0, #ARM_IRQ_FIQ_MASK
    msr     cpsr_c, r0
1:
    b       1b

    .ltorg
    .size arm_restore_context, . - arm_restore_context
