.syntax unified
.arm

.section .init, "ax"
.global _init
.type _init, %function
_init:
    .word 0xEF5AE0EF
    .word 0xFECDAFDE
    .word 0x00000000
    .word 0x00000000

/* OSLoader jumps directly to VM_ROM_BASE + 16 (_init + 16) */
.global _sys_entry
.type _sys_entry, %function
_sys_entry:
    ldr r0, =SYSTEM_STACK
    bic r0, r0, #7
    mov sp, r0
    bl _c_init
1:
    b 1b

.section .text, "ax"
.arm

.global IRQ_ISR
.type IRQ_ISR, %function
IRQ_ISR:
    bic sp, sp, #7
    bl SysIRQ_Handler
1:
    b 1b

.global SWI_ISR
.type SWI_ISR, %function
SWI_ISR:
    bic sp, sp, #7
    bl SysSWI_Handler
1:
    b 1b

.global getCurStackAdr
.type getCurStackAdr, %function
getCurStackAdr:
    mov r0, sp
    bx lr
