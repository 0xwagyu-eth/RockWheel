/***************************************************************************
 * Rows of luma, and chroma readied for them, to RGB565: sw_rgb.c.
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

/* r0 out, r1 luma, r2 chroma, r3 luma's table, r12 the bits a value out of
 * range sets, lr the pixels left. Each word has green from bit 21, red from
 * 11 and blue from 0. */

    /* Two words' values to their ranges, a word's three at once. With half
     * a range added those too low have neither of the two bits above theirs,
     * those too high the upper. r10, r11 used */
    .macro range a, b
    ldr     r11, =0x08010020            /* 64 << 21 | 32 << 11 | 32 */
    add     \a, \a, r11
    add     \b, \b, r11
    .irp    w, \a, \b
    ldr     r11, =0x00400801            /* 5 below the lower of the two */
    and     r10, r11, \w, lsr #6
    bic     r11, r11, \w, lsr #5
    bic     r11, r11, \w, lsr #6
    rsb     r10, r10, r10, lsl #5
    rsb     r11, r11, r11, lsl #5
    orr     \w, \w, r10
    bic     \w, \w, r11
    bic     \w, \w, r12
    .endr
    .endm

    /* a: two pixels from the words a, b; r10 used */
    .macro pack a, b
    orr     \b, \b, \b, lsl #16
    orr     \a, \a, \a, lsr #16
    mov     \b, \b, lsr #16
    orr     \a, \b, \a, lsl #16
    mov     \a, \a, ror #16
    .endm

    /* two pixels of the values y0, y1 in a and b, to a */
    .macro two a, b
    ldr     r10, [r2], #4
    ldr     \a, [r3, \a, lsl #2]
    ldr     \b, [r3, \b, lsl #2]
    add     \a, \a, r10
    add     \b, \b, r10
    orr     r10, \a, \b
    tst     r10, r12
    bne     8f
9:  pack    \a, \b
    .subsection 1
8:  range   \a, \b
    b       9b
    .previous
    .endm

/* void sw_rgb_row(uint32_t *out, const uint8_t *y, const uint32_t *uv,
 *                 const uint32_t *table, int width)      width: of 8 */
    .align 5
    .global sw_rgb_row
    .type sw_rgb_row, %function
sw_rgb_row:
    push    {r4-r11, lr}
    ldr     lr, [sp, #36]
    ldr     r12, =0x18030060            /* 0xc0 << 21 | 0x60 << 11 | 0x60 */
1:  ldrb    r4, [r1], #1
    ldrb    r5, [r1], #1
    ldrb    r6, [r1], #1
    ldrb    r7, [r1], #1
    two     r4, r5
    two     r6, r7
    mov     r5, r6
    ldrb    r6, [r1], #1
    ldrb    r7, [r1], #1
    ldrb    r8, [r1], #1
    ldrb    r9, [r1], #1
    two     r6, r7
    two     r8, r9
    mov     r7, r8
    subs    lr, lr, #8
    stmia   r0!, {r4-r7}
    bgt     1b
    pop     {r4-r11, pc}
    .pool
    .size sw_rgb_row, . - sw_rgb_row

    /* Two pixels of three samples, the first and the next two's average, to
     * a: each instruction waits for none before it. r8 to r11 used */
    .macro three a
    ldrb    \a, [r1], #3
    ldrb    r8, [r1, #-2]
    ldrb    r9, [r1, #-1]
    ldr     r10, [r2], #4
    ldr     \a, [r3, \a, lsl #3]
    add     r8, r8, r9
    ldr     r8, [r3, r8, lsl #2]
    add     \a, \a, r10
    add     r8, r8, r10
    orr     r9, \a, r8
    tst     r9, r12
    bne     8f
9:  pack    \a, r8
    .subsection 1
8:  range   \a, r8
    b       9b
    .previous
    .endm

/* the same of 3 / 2 as much luma, scaled; the table is by twice the sample */
    .align 5
    .global sw_rgb_row_3_2
    .type sw_rgb_row_3_2, %function
sw_rgb_row_3_2:
    push    {r4-r11, lr}
    ldr     lr, [sp, #36]
    ldr     r12, =0x18030060
1:  three   r4
    three   r5
    three   r6
    three   r7
    subs    lr, lr, #8
    stmia   r0!, {r4-r7}
    bgt     1b
    pop     {r4-r11, pc}
    .pool
    .size sw_rgb_row_3_2, . - sw_rgb_row_3_2

/* void sw_rgb_average(uint32_t *d, const uint8_t *a, const uint8_t *b, int n)
 * rounded up, all aligned, n: of 32 */
    .align 5
    .global sw_rgb_average
    .type sw_rgb_average, %function
sw_rgb_average:
    push    {r4-r11, lr}
    ldr     r12, =0x7f7f7f7f
1:  .rept   2
    ldmia   r1!, {r4-r7}
    ldmia   r2!, {r8-r11}
    .irp    p, 4, 5, 6, 7
    .if     \p == 4
    orr     lr, r4, r8
    eor     r4, r4, r8
    .elseif \p == 5
    orr     lr, r5, r9
    eor     r5, r5, r9
    .elseif \p == 6
    orr     lr, r6, r10
    eor     r6, r6, r10
    .else
    orr     lr, r7, r11
    eor     r7, r7, r11
    .endif
    and     r\p, r12, r\p, lsr #1
    sub     r\p, lr, r\p
    .endr
    stmia   r0!, {r4-r7}
    .endr
    subs    r3, r3, #32
    bgt     1b
    pop     {r4-r11, pc}
    .pool
    .size sw_rgb_average, . - sw_rgb_average

/* void sw_rgb_uv(uint32_t *uv, const uint8_t *cb, const uint8_t *cr,
 *                const uint32_t *cb_table, int n)    n: of 4; cr's follows */
    .align 5
    .global sw_rgb_uv
    .type sw_rgb_uv, %function
sw_rgb_uv:
    push    {r4-r11, lr}
    ldr     lr, [sp, #36]
    add     r12, r3, #1024
1:  ldrb    r4, [r1], #1
    ldrb    r5, [r1], #1
    ldrb    r6, [r1], #1
    ldrb    r7, [r1], #1
    ldrb    r8, [r2], #1
    ldrb    r9, [r2], #1
    ldrb    r10, [r2], #1
    ldrb    r11, [r2], #1
    ldr     r4, [r3, r4, lsl #2]
    ldr     r8, [r12, r8, lsl #2]
    ldr     r5, [r3, r5, lsl #2]
    ldr     r9, [r12, r9, lsl #2]
    add     r4, r4, r8
    ldr     r6, [r3, r6, lsl #2]
    ldr     r10, [r12, r10, lsl #2]
    add     r5, r5, r9
    ldr     r7, [r3, r7, lsl #2]
    ldr     r11, [r12, r11, lsl #2]
    add     r6, r6, r10
    subs    lr, lr, #4
    add     r7, r7, r11
    stmia   r0!, {r4-r7}
    bgt     1b
    pop     {r4-r11, pc}
    .size sw_rgb_uv, . - sw_rgb_uv

    /* two of three of cb and cr; r8 to r11 used */
    .macro uvthree a, b
    ldrb    \a, [r1], #3
    ldrb    r8, [r2], #3
    ldrb    \b, [r1, #-2]
    ldrb    r9, [r1, #-1]
    ldr     \a, [r3, \a, lsl #3]
    ldrb    r10, [r2, #-2]
    ldrb    r11, [r2, #-1]
    add     \b, \b, r9
    ldr     r8, [r12, r8, lsl #3]
    ldr     \b, [r3, \b, lsl #2]
    add     r10, r10, r11
    ldr     r10, [r12, r10, lsl #2]
    add     \a, \a, r8
    add     \b, \b, r10
    .endm

/* The same of 3 / 2 as much chroma, scaled as the luma is; the tables are by
 * twice the sample, 512 each. n: of 4 */
    .align 5
    .global sw_rgb_uv_3_2
    .type sw_rgb_uv_3_2, %function
sw_rgb_uv_3_2:
    push    {r4-r11, lr}
    ldr     lr, [sp, #36]
    add     r12, r3, #2048
1:  uvthree r4, r5
    uvthree r6, r7
    subs    lr, lr, #4
    stmia   r0!, {r4-r7}
    bgt     1b
    pop     {r4-r11, pc}
    .size sw_rgb_uv_3_2, . - sw_rgb_uv_3_2
