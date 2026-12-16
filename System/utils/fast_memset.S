/* ARM926 System-only memset. Newlib nano's ARM variant stores one byte
 * per loop. Align before every word store; never write outside [dst,dst+n).
 * C ABI: r0 is both the original destination and the return value.
 */
    .syntax unified
    .arm
    .section .text.memset,"ax",%progbits
    .p2align 2
    .global memset
    .type memset,%function
memset:
    mov     r3,r0
    cmp     r2,#8
    blo     .Ltail
    and     r1,r1,#255
    orr     r1,r1,r1,lsl #8
    orr     r1,r1,r1,lsl #16
    tst     r3,#3
    bne     .Lalign
.Lbulk:
    cmp     r2,#32
    blo     .Lbulk16
    push    {r4,r5}
    mov     r12,r1
    mov     r4,r1
    mov     r5,r1
.Lloop32:
    stmia   r3!,{r1,r4,r5,r12}
    stmia   r3!,{r1,r4,r5,r12}
    subs    r2,r2,#32
    cmp     r2,#32
    bhs     .Lloop32
    pop     {r4,r5}
.Lbulk16:
    cmp     r2,#16
    blo     .Lwords
.Lloop16:
    str     r1,[r3],#4
    str     r1,[r3],#4
    str     r1,[r3],#4
    str     r1,[r3],#4
    sub     r2,r2,#16
    cmp     r2,#16
    bhs     .Lloop16
.Lwords:
    tst     r2,#8
    strne   r1,[r3],#4
    strne   r1,[r3],#4
    tst     r2,#4
    strne   r1,[r3],#4
    and     r2,r2,#3
.Ltail:
    cmp     r2,#0
    bxeq    lr
.Lbytes:
    strb    r1,[r3],#1
    subs    r2,r2,#1
    bne     .Lbytes
    bx      lr
.Lalign:
    strb    r1,[r3],#1
    sub     r2,r2,#1
    tst     r3,#3
    bne     .Lalign
    b       .Lbulk
    .size memset,.-memset
    .section .note.GNU-stack,"",%progbits
