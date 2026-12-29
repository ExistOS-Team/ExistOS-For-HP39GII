/* Small ARM926 bulk memory for the Loader. Device registers and virtual
 * pages deliberately retain byte access: do not widen MMIO or introduce
 * multi-transfer operations across guest page faults. No speculative word
 * access at the ends. r0 (the original destination) is always returned. */
#include "SystemConfig.h"
#if MEMORY_BASE != 0 || MEMORY_SIZE != 524288
#error Recheck Loader fast memory range for this memory map
#endif
.syntax unified
.arm
.section .text.memset,"ax",%progbits
.p2align 2
.global memset
.type memset,%function
memset:
    mov     r3,r0
    cmp     r2,#16
    blo     .Lsetbytes
    cmp     r0,#0x80000
    bhs     .Lsetbytes
    rsb     ip,r0,#0x80000
    cmp     r2,ip
    bhi     .Lsetbytes
    and     r1,r1,#255
    orr     r1,r1,r1,lsl #8
    orr     r1,r1,r1,lsl #16
.Lsa:
    tst     r3,#3
    strbne  r1,[r3],#1
    subne   r2,r2,#1
    bne     .Lsa
    cmp     r2,#16
    blo     .Lsw
    push    {r4,r5}
    mov     r4,r1
    mov     r5,r1
    mov     ip,r1
    sub     r2,r2,#16
.Lsb:
    stmia   r3!,{r1,r4,r5,ip}
    subs    r2,r2,#16
    bhs     .Lsb
    add     r2,r2,#16
    pop     {r4,r5}
.Lsw:
    cmp     r2,#4
    strhs   r1,[r3],#4
    subhs   r2,r2,#4
    bhs     .Lsw
.Lsetbytes:
    cmp     r2,#0
    bxeq    lr
.Ls1:
    strb    r1,[r3],#1
    subs    r2,r2,#1
    bne     .Ls1
    bx      lr
.size memset,.-memset

.section .text.memcpy,"ax",%progbits
.p2align 2
.global memcpy
.type memcpy,%function
memcpy:
    mov     ip,r0
    cmp     r2,#16
    blo     .Lcb
    orr     r3,r0,r1
    cmp     r3,#0x80000
    bhs     .Lcb
    cmp     r0,r1
    movhs   r3,r0
    movlo   r3,r1
    rsb     r3,r3,#0x80000
    cmp     r2,r3
    bhi     .Lcb
    eor     r3,r0,r1
    tst     r3,#3
    bne     .Lmis
.Lca:
    tst     ip,#3
    ldrbne  r3,[r1],#1
    strbne  r3,[ip],#1
    subne   r2,r2,#1
    bne     .Lca
    cmp     r2,#16
    blo     .Lcw
    push    {r4-r6,lr}
    sub     r2,r2,#16
.Lc16:
    ldmia   r1!,{r3-r6}
    stmia   ip!,{r3-r6}
    subs    r2,r2,#16
    bhs     .Lc16
    add     r2,r2,#16
    pop     {r4-r6,lr}
.Lcw:
    cmp     r2,#4
    ldrhs   r3,[r1],#4
    strhs   r3,[ip],#4
    subhs   r2,r2,#4
    bhs     .Lcw
.Lcb:
    cmp     r2,#0
    bxeq    lr
.Lc1:
    ldrb    r3,[r1],#1
    strb    r3,[ip],#1
    subs    r2,r2,#1
    bne     .Lc1
    bx      lr
/* Misaligned source: form the first carry only from bytes inside the
 * span. Each subsequent aligned load is allowed only if all four bytes
 * still belong to the source. Do not round the source pointer down. */
.Lmis:
    cmp     r2,#32
    blo     .Lcb
.Lma:
    tst     ip,#3
    ldrbne  r3,[r1],#1
    strbne  r3,[ip],#1
    subne   r2,r2,#1
    bne     .Lma
    push    {r4-r8,lr}
    rsb     r4,r1,#0
    and     r4,r4,#3
    mov     r5,r4,lsl #3
    rsb     r6,r5,#32
    mov     r7,#0
    mov     r8,#0
.Lseed:
    ldrb    r3,[r1],#1
    orr     r7,r7,r3,lsl r8
    add     r8,r8,#8
    cmp     r8,r5
    blo     .Lseed
    sub     r2,r2,r4
.Lmerge:
    cmp     r2,#4
    blo     .Lrest
    ldr     r3,[r1],#4
    orr     r7,r7,r3,lsl r5
    str     r7,[ip],#4
    mov     r7,r3,lsr r6
    sub     r2,r2,#4
    b       .Lmerge
.Lrest:
    sub     r1,r1,r4
    add     r2,r2,r4
    pop     {r4-r8,lr}
    b       .Lcb
.size memcpy,.-memcpy

/* Only called from the 2048-byte LLAPI staging lease after the existing
 * user-range validation. Ordinary aligned guest RAM uses precise, single
 * word accesses: no LDM/STM or address writeback touches a faultable page.
 * Each aligned word fits within one tiny ARM page. Unknown mappings,
 * MMIO-like ranges and unaligned callers retain the previous memcpy. */
.section .text.ftl_copy_staged_page,"ax",%progbits
.p2align 2
.global ftl_copy_staged_page
.type ftl_copy_staged_page,%function
ftl_copy_staged_page:
    tst     r2,#3
    bne     .Lstage_fallback
    sub     r3,r2,#VM_RAM_BASE
    cmp     r3,#VM_RAM_SIZE
    bhs     .Lstage_fallback
    add     r3,r3,#2048
    cmp     r3,#VM_RAM_SIZE
    bhi     .Lstage_fallback
    add     ip,r0,#2048
.Lstage_loop:
    ldr     r3,[r1,#0]
    str     r3,[r0,#0]
    ldr     r3,[r1,#4]
    str     r3,[r0,#4]
    ldr     r3,[r1,#8]
    str     r3,[r0,#8]
    ldr     r3,[r1,#12]
    str     r3,[r0,#12]
    add     r1,r1,#16
    add     r0,r0,#16
    cmp     r0,ip
    bne     .Lstage_loop
    bx      lr
.Lstage_fallback:
    mov     r2,#2048
    b       memcpy
.size ftl_copy_staged_page,.-ftl_copy_staged_page
.section .note.GNU-stack,"",%progbits
