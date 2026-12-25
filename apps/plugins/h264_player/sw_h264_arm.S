/***************************************************************************
 * Pixel routines of the software H.264 decoder for ARMv5: sw_h264_dsp.h.
 *
 * The ARM926EJ-S does not allocate a cache line on a write, so what goes to
 * a picture is written once, in bursts, from blocks in the cache.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/
    .syntax unified
    .arm
    .text

/* void swh_copy16(uint8_t *dst, int ds, const uint8_t *src, int ss, int h) */
    .align 5
    .global swh_copy16
    .type swh_copy16, %function
swh_copy16:
    push    {r4-r8, lr}
    ldr     ip, [sp, #24]
    and     lr, r2, #3
    bic     r2, r2, #3
    cmp     lr, #2
    beq     .Lc16_2
    bhi     .Lc16_3
    cmp     lr, #1
    beq     .Lc16_1
1:  ldmia   r2, {r4-r7}
    add     r2, r2, r3
    subs    ip, ip, #1
    stmia   r0, {r4-r7}
    add     r0, r0, r1
    bne     1b
    pop     {r4-r8, pc}
    .macro copy16 sh
1:  ldmia   r2, {r4-r8}
    add     r2, r2, r3
    subs    ip, ip, #1
    lsr     r4, r4, #\sh
    orr     r4, r4, r5, lsl #(32 - \sh)
    lsr     r5, r5, #\sh
    orr     r5, r5, r6, lsl #(32 - \sh)
    lsr     r6, r6, #\sh
    orr     r6, r6, r7, lsl #(32 - \sh)
    lsr     r7, r7, #\sh
    orr     r7, r7, r8, lsl #(32 - \sh)
    stmia   r0, {r4-r7}
    add     r0, r0, r1
    bne     1b
    pop     {r4-r8, pc}
    .endm
.Lc16_1:
    copy16  8
.Lc16_2:
    copy16  16
.Lc16_3:
    copy16  24
    .size swh_copy16, . - swh_copy16

/* void swh_copy8(uint8_t *dst, int ds, const uint8_t *src, int ss, int h) */
    .align 5
    .global swh_copy8
    .type swh_copy8, %function
swh_copy8:
    push    {r4-r6, lr}
    ldr     ip, [sp, #16]
    and     lr, r2, #3
    bic     r2, r2, #3
    cmp     lr, #2
    beq     .Lc8_2
    bhi     .Lc8_3
    cmp     lr, #1
    beq     .Lc8_1
1:  ldmia   r2, {r4-r5}
    add     r2, r2, r3
    subs    ip, ip, #1
    stmia   r0, {r4-r5}
    add     r0, r0, r1
    bne     1b
    pop     {r4-r6, pc}
    .macro copy8 sh
1:  ldmia   r2, {r4-r6}
    add     r2, r2, r3
    subs    ip, ip, #1
    lsr     r4, r4, #\sh
    orr     r4, r4, r5, lsl #(32 - \sh)
    lsr     r5, r5, #\sh
    orr     r5, r5, r6, lsl #(32 - \sh)
    stmia   r0, {r4-r5}
    add     r0, r0, r1
    bne     1b
    pop     {r4-r6, pc}
    .endm
.Lc8_1:
    copy8   8
.Lc8_2:
    copy8   16
.Lc8_3:
    copy8   24
    .size swh_copy8, . - swh_copy8

/* void swh_avg16(uint8_t *dst, int ds, const uint8_t *a, const uint8_t *b,
 *                int h)
 * a and b are aligned, 16 a row. */
    .macro avgw a, b
    orr     lr, \a, \b
    eor     \a, \a, \b
    and     \a, r12, \a, lsr #1
    sub     \a, lr, \a
    .endm
    .align 5
    .global swh_avg16
    .type swh_avg16, %function
swh_avg16:
    push    {r4-r11, lr}
    ldr     r12, =0x7f7f7f7f
1:  ldmia   r2!, {r4-r7}
    ldmia   r3!, {r8-r11}
    avgw    r4, r8
    avgw    r5, r9
    avgw    r6, r10
    avgw    r7, r11
    ldr     r8, [sp, #36]
    stmia   r0, {r4-r7}
    add     r0, r0, r1
    subs    r8, r8, #1
    str     r8, [sp, #36]
    bne     1b
    pop     {r4-r11, pc}
    .size swh_avg16, . - swh_avg16

    .align 5
    .global swh_avg8
    .type swh_avg8, %function
swh_avg8:
    push    {r4-r9, lr}
    ldr     r12, =0x7f7f7f7f
    ldr     r8, [sp, #28]
1:  ldmia   r2, {r4-r5}
    ldmia   r3, {r6-r7}
    add     r2, r2, #16
    add     r3, r3, #16
    avgw    r4, r6
    avgw    r5, r7
    subs    r8, r8, #1
    stmia   r0, {r4-r5}
    add     r0, r0, r1
    bne     1b
    pop     {r4-r9, pc}
    .size swh_avg8, . - swh_avg8
    .pool

/* void swh_biw(uint8_t *dst, int ds, const uint8_t *a, const uint8_t *b,
 *              int w, int h, int w0, int w1)
 * dst = (a * w0 + b * w1 + 32) >> 6, both weights 0 to 64 and 64 together, so
 * two samples fit a word and none needs clipping. w: 4, 8 or 16. */
    .align 5
    .global swh_biw
    .type swh_biw, %function
swh_biw:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]       /* w */
    ldr     r10, [sp, #44]      /* w0 */
    ldr     r11, [sp, #48]      /* w1 */
    ldr     r12, =0x00ff00ff
    ldr     lr, =0x00200020
    sub     r1, r1, r4
    str     r1, [sp, #44]
    rsb     r1, r4, #16
    str     r1, [sp, #48]
2:  ldr     r1, [sp, #36]
1:  ldr     r4, [r2], #4
    ldr     r6, [r3], #4
    subs    r1, r1, #4
    and     r5, r12, r4, lsr #8
    and     r4, r4, r12
    and     r7, r12, r6, lsr #8
    and     r6, r6, r12
    mla     r8, r4, r10, lr
    mla     r9, r5, r10, lr
    mla     r4, r6, r11, r8
    mla     r5, r7, r11, r9
    and     r4, r12, r4, lsr #6
    and     r5, r12, r5, lsr #6
    orr     r4, r4, r5, lsl #8
    str     r4, [r0], #4
    bne     1b
    ldr     r4, [sp, #44]
    ldr     r5, [sp, #48]
    ldr     r1, [sp, #40]
    add     r0, r0, r4
    add     r2, r2, r5
    add     r3, r3, r5
    subs    r1, r1, #1
    str     r1, [sp, #40]
    bne     2b
    pop     {r4-r11, pc}
    .pool
    .size swh_biw, . - swh_biw

/* void swh_mix(uint8_t *dst, const uint8_t *a, const uint8_t *b, int stride,
 *              int w, int h)
 * the rounded up average of two pictures' blocks, all aligned and stride a
 * row. w: 16 or 8, h: even. */
    .align 5
    .global swh_mix
    .type swh_mix, %function
swh_mix:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r12, =0x7f7f7f7f
    cmp     r4, #8
    beq     2f
1:  ldmia   r1, {r4-r7}
    ldmia   r2, {r8-r11}
    add     r1, r1, r3
    add     r2, r2, r3
    avgw    r4, r8
    avgw    r5, r9
    avgw    r6, r10
    avgw    r7, r11
    stmia   r0, {r4-r7}
    add     r0, r0, r3
    ldmia   r1, {r4-r7}
    ldmia   r2, {r8-r11}
    add     r1, r1, r3
    add     r2, r2, r3
    avgw    r4, r8
    avgw    r5, r9
    avgw    r6, r10
    avgw    r7, r11
    ldr     r8, [sp, #40]
    stmia   r0, {r4-r7}
    add     r0, r0, r3
    subs    r8, r8, #2
    str     r8, [sp, #40]
    bne     1b
    pop     {r4-r11, pc}
2:  ldr     r10, [sp, #40]
3:  ldmia   r1, {r4-r5}
    ldmia   r2, {r6-r7}
    add     r1, r1, r3
    add     r2, r2, r3
    avgw    r4, r6
    avgw    r5, r7
    subs    r10, r10, #1
    stmia   r0, {r4-r5}
    add     r0, r0, r3
    bne     3b
    pop     {r4-r11, pc}
    .pool
    .size swh_mix, . - swh_mix

/* void swh_mixw(uint8_t *dst, const uint8_t *a, const uint8_t *b, int stride,
 *               int w, int h, int w0)
 * the same, (a * w0 + b * (64 - w0) + 32) >> 6, w0 from 0 to 64: which is
 * (b << 6) + (a - b) * w0 + 32, two samples a word. Where all four are the
 * same in both, as often in what is still, there's nothing to do. */
    .align 5
    .global swh_mixw
    .type swh_mixw, %function
swh_mixw:
    push    {r4-r11, lr}
    ldr     r4, [sp, #36]
    ldr     r11, [sp, #44]
    ldr     r12, =0x00ff00ff
    ldr     lr, =0x00200020
    sub     r3, r3, r4
    orr     r11, r11, r4, lsl #14       /* w in the top, w0 in the bottom */
    str     r11, [sp, #44]
    cmp     r4, #4
    bne     5f
1:  ldr     r11, [sp, #44]
2:  ldr     r4, [r1], #4
    ldr     r5, [r2], #4
    sub     r11, r11, #4 << 14
    and     r6, r12, r4
    teq     r4, r5
    beq     3f
    and     r7, r12, r5
    and     r8, r12, r4, lsr #8
    and     r9, r12, r5, lsr #8
    sub     r6, r6, r7
    add     r7, lr, r7, lsl #6
    sub     r8, r8, r9
    add     r9, lr, r9, lsl #6
    and     r10, r11, #127
    mla     r5, r6, r10, r7
    mla     r7, r8, r10, r9
    and     r4, r12, r5, lsr #6
    and     r7, r7, r12, lsl #6
    orr     r4, r4, r7, lsl #2
3:  cmp     r11, #1 << 14
    str     r4, [r0], #4
    bhs     2b
    ldr     r4, [sp, #40]
    add     r0, r0, r3
    add     r1, r1, r3
    add     r2, r2, r3
    subs    r4, r4, #1
    str     r4, [sp, #40]
    bne     1b
    pop     {r4-r11, pc}
    /* a to the blend of a and b; r8 to r10 used */
    .macro blend a, b
    and     r8, r12, \a
    and     r9, r12, \b
    and     \a, r12, \a, lsr #8
    and     \b, r12, \b, lsr #8
    sub     r8, r8, r9
    add     r9, lr, r9, lsl #6
    sub     \a, \a, \b
    add     \b, lr, \b, lsl #6
    and     r10, r11, #127
    mla     r8, r10, r8, r9
    mla     \a, r10, \a, \b
    and     r8, r12, r8, lsr #6
    and     \a, \a, r12, lsl #6
    orr     \a, r8, \a, lsl #2
    .endm
    /* w 8 or 16: two words at once, the same in both most often */
5:  ldr     r11, [sp, #44]
6:  ldmia   r1!, {r4-r5}
    ldmia   r2!, {r6-r7}
    sub     r11, r11, #8 << 14
    teq     r4, r6
    teqeq   r5, r7
    bne     8f
7:  cmp     r11, #1 << 14
    stmia   r0!, {r4-r5}
    bhs     6b
    ldr     r4, [sp, #40]
    add     r0, r0, r3
    add     r1, r1, r3
    add     r2, r2, r3
    subs    r4, r4, #1
    str     r4, [sp, #40]
    bne     5b
    pop     {r4-r11, pc}
8:  blend   r4, r6
    blend   r5, r7
    b       7b
    .pool
    .size swh_mixw, . - swh_mixw
