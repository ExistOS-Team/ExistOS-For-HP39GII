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
    /* Long 4bpp strips and CAS buffers amortize saved registers. Eight
     * words per store-multiple, four stores per 128 bytes. Never overrun. */
    cmp     r2,#128
    blo     .Lbulk32
    push    {r4-r9}
    mov     r12,r1
    mov     r4,r1
    mov     r5,r1
    mov     r6,r1
    mov     r7,r1
    mov     r8,r1
    mov     r9,r1
    sub     r2,r2,#128
.Lloop128:
    stmia   r3!,{r1,r4-r9,r12}
    stmia   r3!,{r1,r4-r9,r12}
    stmia   r3!,{r1,r4-r9,r12}
    stmia   r3!,{r1,r4-r9,r12}
    subs    r2,r2,#128
    bhs     .Lloop128
    add     r2,r2,#128
    pop     {r4-r9}
.Lbulk32:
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
/* Aligned bounded rectangle, at least two backed words per row; arg1's
 * row pointer starts exactly at the first word touched. Nibble edge masks
 * preserve neighboring content. Caller validates the backing store/clip. */
    .section .text.hp39_paint_rows,"ax",%progbits
    .p2align 2
    .global hp39_paint_rows
    .type hp39_paint_rows,%function
hp39_paint_rows:
    push    {r4-r10,lr}
    ldr     r4,[sp,#32]
    ldr     r5,[sp,#36]
    ldr     r6,[sp,#40]
    mov     r7,r4
    mov     r8,r4
    mov     r9,r4
    sub     r3,r3,r1,lsl #2
    sub     r3,r3,#8
.Lstriprow:
    ldr     r12,[r0]
    eor     r12,r12,r4
    bic     r12,r12,r5
    eor     r12,r12,r4
    str     r12,[r0],#4
    movs    r10,r1,lsr #3
    beq     .Lstriptail
.Lstrip8:
    stmia   r0!,{r4,r7,r8,r9}
    stmia   r0!,{r4,r7,r8,r9}
    subs    r10,r10,#1
    bne     .Lstrip8
.Lstriptail:
    tst     r1,#4
    stmiane r0!,{r4,r7,r8,r9}
    tst     r1,#2
    stmiane r0!,{r4,r7}
    tst     r1,#1
    strne   r4,[r0],#4
    ldr     r12,[r0]
    eor     r12,r12,r4
    bic     r12,r12,r6
    eor     r12,r12,r4
    str     r12,[r0],#4
    subs    r2,r2,#1
    addne   r0,r0,r3
    bne     .Lstriprow
    pop     {r4-r10,pc}
    .size hp39_paint_rows,.-hp39_paint_rows
    .section .note.GNU-stack,"",%progbits
