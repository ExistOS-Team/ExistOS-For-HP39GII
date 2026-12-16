/* ARM926 System-only fast memcpy & memmove.
 * Replaces Newlib-nano's byte-by-byte loops with aligned word / 32-byte LDMIA/STMIA
 * bursts for same-alignment copies and word-shift-combine for misaligned copies.
 * C ABI: r0 is preserved and returned; n == 0 never dereferences pointers.
 */
    .syntax unified
    .arm

    .section .text.memcpy,"ax",%progbits
    .p2align 2
    .global memcpy
    .type memcpy,%function
memcpy:
    cmp     r2,#0
    bxeq    lr
    mov     r12,r0
    cmp     r2,#8
    blo     .Lmc_bytes
    eor     r3,r12,r1
    tst     r3,#3
    bne     .Lmc_unaligned

    /* Same alignment mod 4: align head to 4 bytes */
    tst     r12,#3
    beq     .Lmc_aligned
.Lmc_align_head:
    ldrb    r3,[r1],#1
    strb    r3,[r12],#1
    sub     r2,r2,#1
    tst     r12,#3
    bne     .Lmc_align_head

.Lmc_aligned:
    cmp     r2,#32
    blo     .Lmc_words
    push    {r4-r10}
.Lmc_loop32:
    ldmia   r1!,{r3-r10}
    stmia   r12!,{r3-r10}
    sub     r2,r2,#32
    cmp     r2,#32
    bhs     .Lmc_loop32
    pop     {r4-r10}

.Lmc_words:
    cmp     r2,#4
    blo     .Lmc_tail
.Lmc_word_loop:
    ldr     r3,[r1],#4
    str     r3,[r12],#4
    sub     r2,r2,#4
    cmp     r2,#4
    bhs     .Lmc_word_loop

.Lmc_tail:
    cmp     r2,#0
    bxeq    lr
.Lmc_bytes:
    ldrb    r3,[r1],#1
    strb    r3,[r12],#1
    subs    r2,r2,#1
    bne     .Lmc_bytes
    bx      lr

    /* Different alignment mod 4: align dst to 4 bytes, then word-load/shift-combine */
.Lmc_unaligned:
    tst     r12,#3
    beq     .Lmc_unal_dst_ok
.Lmc_unal_align_dst:
    ldrb    r3,[r1],#1
    strb    r3,[r12],#1
    sub     r2,r2,#1
    tst     r12,#3
    bne     .Lmc_unal_align_dst

.Lmc_unal_dst_ok:
    cmp     r2,#8
    blo     .Lmc_tail
    push    {r4-r6}
    and     r4,r1,#3
    bic     r1,r1,#3
    lsl     r5,r4,#3            /* r5 = shift_right = (src & 3) * 8 (8, 16, or 24) */
    rsb     r6,r5,#32           /* r6 = shift_left = 32 - shift_right */
    ldr     r3,[r1],#4          /* preload first aligned word containing src[0..] */
    lsr     r3,r3,r5
.Lmc_unal_loop:
    ldr     r4,[r1],#4
    orr     r3,r3,r4,lsl r6
    str     r3,[r12],#4
    lsr     r3,r4,r5
    sub     r2,r2,#4
    cmp     r2,#4
    bhs     .Lmc_unal_loop
    /* Rewind r1 to exact next unread byte: r1 - 4 + (r5 >> 3) */
    sub     r1,r1,#4
    add     r1,r1,r5,lsr #3
    pop     {r4-r6}
    b       .Lmc_tail
    .size memcpy,.-memcpy

    .section .text.memmove,"ax",%progbits
    .p2align 2
    .global memmove
    .type memmove,%function
memmove:
    cmp     r2,#0
    bxeq    lr
    cmp     r0,r1
    bxeq    lr
    sub     r3,r0,r1
    cmp     r3,r2
    bhs     memcpy              /* no backward overlap: tail-call fast memcpy */

    /* Backward copy: dst > src && dst < src + n */
    add     r12,r0,r2
    add     r1,r1,r2
    cmp     r2,#16
    blo     .Lmm_back_bytes
    eor     r3,r12,r1
    tst     r3,#3
    bne     .Lmm_back_bytes

    /* Same alignment mod 4: align end pointers down to 4-byte boundary */
    tst     r12,#3
    beq     .Lmm_back_aligned
.Lmm_back_align:
    ldrb    r3,[r1,#-1]!
    strb    r3,[r12,#-1]!
    sub     r2,r2,#1
    tst     r12,#3
    bne     .Lmm_back_align

.Lmm_back_aligned:
    cmp     r2,#16
    blo     .Lmm_back_words
    push    {r4-r6}
.Lmm_back_loop16:
    ldmdb   r1!,{r3-r6}
    stmdb   r12!,{r3-r6}
    sub     r2,r2,#16
    cmp     r2,#16
    bhs     .Lmm_back_loop16
    pop     {r4-r6}

.Lmm_back_words:
    cmp     r2,#4
    blo     .Lmm_back_tail
.Lmm_back_word_loop:
    ldr     r3,[r1,#-4]!
    str     r3,[r12,#-4]!
    sub     r2,r2,#4
    cmp     r2,#4
    bhs     .Lmm_back_word_loop

.Lmm_back_tail:
    cmp     r2,#0
    bxeq    lr
.Lmm_back_bytes:
    ldrb    r3,[r1,#-1]!
    strb    r3,[r12,#-1]!
    subs    r2,r2,#1
    bne     .Lmm_back_bytes
    bx      lr
    .size memmove,.-memmove

    .section .note.GNU-stack,"",%progbits
