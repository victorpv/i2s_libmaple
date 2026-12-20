@ imdct36_thumb2.S - hand-written Thumb-2 (Cortex-M3) idct9 and IMDCT36
@ for the Helix fixed-point MP3 decoder (imdct.cpp).
@ Bit-exact with the C code; no external calls; uses xmp3_imdctWin from trigtabs.cpp.
    .syntax unified
    .thumb

/* ------------------------------------------------------------------ */
/* IDCT9_BODY: r12 -> x[0..8] (in place), clobbers r0-r11, lr          */
/* ------------------------------------------------------------------ */
.macro IDCT9_BODY
    ldr   r1, [r12, #0]         @ x0
    ldrd  r2, r3, [r12, #4]     @ x1, x2
    ldrd  r4, r5, [r12, #12]    @ x3, x4
    ldrd  r6, r7, [r12, #20]    @ x5, x6
    ldrd  r8, r9, [r12, #28]    @ x7, x8

    sub.w r0, r1, r7            @ a1  = x0 - x6
    add.w r1, r1, r7, asr #1    @ a12 = x0 + (x6 >> 1)
    add.w r10, r2, r6           @ a3  = x1 + x5
    add.w r11, r2, r8           @ a7  = x1 + x7
    sub.w r7, r2, r6            @ a2  = x1 - x5
    sub.w r2, r7, r8            @ a10 = a2 - x7
    sub.w r8, r6, r8            @ a9  = x5 - x7
    add.w r6, r3, r5            @ a5  = x2 + x4
    add.w r7, r3, r9            @ a6  = x2 + x8
    sub.w r5, r3, r5            @ a4  = x2 - x4
    sub.w r5, r5, r9            @ a11 = a4 - x8
    sub.w r9, r7, r6            @ a8  = a6 - a5

    add.w r3, r0, r5, asr #1    @ a15 = a1 + (a11 >> 1)
    sub.w r5, r0, r5            @ out4 = a1 - a11
    str   r5, [r12, #16]
    mov   r0, r3                @ r0 = a15

    ldr   r3, =0x6ed9eba1       @ c9_0
    smull r5, r4, r4, r3        @ r4 = m1  (x3)
    smull r5, r2, r2, r3        @ r2 = m3  (a10)
    sub.w lr, r1, r4, lsl #1    @ a14 = a12 - (m1 << 1)
    add.w r1, r1, r4, lsl #1    @ a13 = a12 + (m1 << 1)

    ldr   r3, =0x620dbe8b       @ c9_1
    smull r4, r5, r6, r3        @ r5 = m5  (a5)
    smull r4, r9, r9, r3        @ r9 = m7  (a8)

    ldr   r3, =0x163a1a7e       @ c9_2
    smull r4, r7, r7, r3        @ r7 = m6  (a6)
    smull r4, r6, r6, r3        @ r6 = m8  (a5)

    lsls  r5, r5, #1            @ M5
    add.w r7, r5, r7, lsl #1    @ a16 = M5 + M6
    lsls  r9, r9, #1            @ M7
    sub.w r6, r9, r6, lsl #1    @ a17 = M7 - M8
    add.w r9, r7, r6            @ a18 = a16 + a17

    ldr   r3, =0x5246dd49       @ c9_3
    smull r4, r5, r8, r3        @ r5 = m9  (a9)
    smull r4, r10, r10, r3      @ r10 = m11 (a3)

    ldr   r3, =0x7e0e2e32       @ c9_4
    smull r4, r11, r11, r3      @ r11 = m10 (a7)
    smull r4, r8, r8, r3        @ r8  = m12 (a9)

    lsls  r5, r5, #1            @ M9
    add.w r11, r5, r11, lsl #1  @ a19 = M9 + M10
    lsls  r10, r10, #1          @ M11
    sub.w r8, r10, r8, lsl #1   @ a20 = M11 - M12

    add.w r3, r0, r2, lsl #1    @ out1 = a15 + (m3 << 1)
    sub.w r4, r0, r2, lsl #1    @ out7 = a15 - (m3 << 1)
    str   r3, [r12, #4]
    str   r4, [r12, #28]

    sub.w r10, r8, r11          @ a21 = a20 - a19
    sub.w r3, lr, r9            @ a26 = a14 - a18
    sub.w r3, r3, r10           @ out3 = a26 - a21
    str   r3, [r12, #12]
    sub.w r3, r1, r9            @ a27 = a13 - a18
    add.w r3, r3, r10           @ out5 = a27 + a21
    str   r3, [r12, #20]
    add.w r3, r1, r7            @ a22 = a13 + a16
    add.w r3, r3, r11           @ out0 = a22 + a19
    str   r3, [r12, #0]
    add.w r3, lr, r7            @ a23 = a14 + a16
    sub.w r3, r3, r11           @ out8 = a23 - a19
    str   r3, [r12, #32]
    add.w r3, lr, r6            @ a24 = a14 + a17
    add.w r3, r3, r8            @ out2 = a24 + a20
    str   r3, [r12, #8]
    add.w r3, r1, r6            @ a25 = a13 + a17
    sub.w r3, r3, r8            @ out6 = a25 - a20
    str   r3, [r12, #24]
.endm

    .global xmp3_idct9
    .type   xmp3_idct9, %function
    .thumb_func
xmp3_idct9:
    push  {r4-r11, lr}
    mov   r12, r0
    IDCT9_BODY
    pop   {r4-r11, pc}
    .size xmp3_idct9, .-xmp3_idct9

/* ------------------------------------------------------------------ */
/* frame layout of xmp3_IMDCT36 after push {r4-r11,lr} + sub sp,#176:    */
/*   sp+0..32   xBuf even[0..8]                                        */
/*   sp+36..68  xBuf odd[0..8]                                         */
/*   sp+72..140 xPrevWin[0..17]                                        */
/*   sp+144 blockIdx                                                   */
/*   sp+148 es                                                         */
/*   sp+152 btCurr                                                     */
/*   sp+156 btPrev                                                     */
/*   sp+160 y                                                          */
/*   sp+164 xPrev base                                                 */
/*   sp+168 loop counter (slow window loop)                            */
/*   incoming stack args at sp+212: btPrev, sp+216: blockIdx,          */
/*   sp+220: gb                                                        */
/* ------------------------------------------------------------------ */

@ one iteration of the fast window loop (btCurr == btPrev == 0)
.macro FAST_WIN i, cv, w0, w1
    ldr.w r0, [sp, #(32 - 4*\i)]    @ xe = xBuf[i]
    ldr.w r1, [sp, #(68 - 4*\i)]    @ xo = xBuf[9 + i]
    ldr   r2, =\cv
    smull r3, r1, r2, r1            @ xo = MULSHIFT32(c18, xo)
    ldr   r4, [r10]                 @ old = xPrev[i]
    asrs  r0, r0, #2                @ xe >>= 2
    add.w r5, r1, r0
    str   r5, [r10], #4             @ xPrev[i] = xe + xo
    sub.w r6, r0, r1                @ nd = xe - xo
    sub.w r7, r6, r4                @ t  = nd - old
    ldr   r2, =\w0
    ldr   r3, =\w1
    smull r8, r5, r7, r2            @ v0 = MULSHIFT32(t, fastWin36[2i])
    smull r8, r2, r7, r3            @ v1 = MULSHIFT32(t, fastWin36[2i+1])
    rsb.w r5, r6, r5, lsl #2        @ yLo = (v0 << 2) - nd
    rsb.w r2, r4, r2, lsl #2        @ yHi = (v1 << 2) - old
    str.w r5, [r11, #(128*\i)]
    str.w r2, [r11, #(128*(17-\i))]
    eor.w r0, r5, r5, asr #31
    sub.w r0, r0, r5, asr #31
    orr.w r9, r9, r0
    eor.w r0, r2, r2, asr #31
    sub.w r0, r0, r2, asr #31
    orr.w r9, r9, r0
.endm

@ accumulate one pair of coefficients (es == 0), unrolled
.macro ACC_ES0 i
    ldmdb r0!, {r1, r2}             @ r1 = x[2i], r2 = x[2i+1]
    sub.w r6, r2, r6                @ acc1 = x[2i+1] - acc1
    sub.w r7, r6, r7                @ acc2 = acc1 - acc2
    str   r7, [r3, #36]             @ xBuf[i + 9] = acc2 (odd)
    sub.w r6, r1, r6                @ acc1 = x[2i] - acc1
    str   r6, [r3], #-4             @ xBuf[i] = acc1 (even)
.endm

@ CLIP_2N(d, 31 - es): sign = d>>31; if sign != d>>n: d = sign ^ mask
@ clobbers r2, r3; n in \nreg, mask in \maskreg
.macro CLIP d, nreg, maskreg
    asr.w r2, \d, #31
    asr.w r3, \d, \nreg
    cmp   r3, r2
    it    ne
    eorne \d, r2, \maskreg
.endm

.macro ABS_OR d
    eor.w r2, \d, \d, asr #31
    sub.w r2, r2, \d, asr #31
    orr.w r9, r9, r2
.endm

    .global xmp3_IMDCT36
    .type   xmp3_IMDCT36, %function
    .thumb_func
xmp3_IMDCT36:
    push  {r4-r11, lr}
    sub   sp, sp, #176
    ldr   r4, [sp, #220]        @ gb
    ldr   r5, [sp, #216]        @ blockIdx
    ldr   r6, [sp, #212]        @ btPrev
    str   r5, [sp, #144]
    str   r6, [sp, #156]
    str   r3, [sp, #152]        @ btCurr
    str   r2, [sp, #160]        @ y
    str   r1, [sp, #164]        @ xPrev base

    movs  r5, #0
    cmp   r4, #7
    it    lt
    rsblt r5, r4, #7            @ es = 7 - gb (if gb < 7)
    str   r5, [sp, #148]

    add.w r0, r0, #72           @ xCurr + 18
    add.w r3, sp, #32           @ &xBuf even[8]
    movs  r6, #0                @ acc1 = 0
    movs  r7, #0                @ acc2 = 0
    cmp   r4, #7
    blt   .Lacc_es

    .rept 9
    ACC_ES0
    .endr
    b     .Lacc_done

.Lacc_es:
    ldr   r8, [sp, #164]        @ xPrev base
    movs  r4, #9
.Lacc_es_loop:
    ldr.w r2, [r0, #-4]!        @ x[2i+1]
    asr.w r2, r2, r5
    sub.w r6, r2, r6
    sub.w r7, r6, r7
    str.w r7, [r3, #36]         @ xBuf[i+9]
    ldr.w r1, [r0, #-4]!        @ x[2i]
    asr.w r1, r1, r5
    sub.w r6, r1, r6
    str.w r6, [r3], #-4         @ xBuf[i]
    ldr   r1, [r8]
    asr.w r1, r1, r5
    str   r1, [r8], #4          @ xPrev[i] >>= es
    subs  r4, r4, #1
    bne   .Lacc_es_loop

.Lacc_done:
    ldr   r0, [sp, #0]
    ldr   r1, [sp, #36]
    asrs  r0, r0, #1
    asrs  r1, r1, #1
    str   r0, [sp, #0]          @ xBuf[0] >>= 1
    str   r1, [sp, #36]         @ xBuf[9] >>= 1

    add.w r12, sp, #0
    IDCT9_BODY
    add.w r12, sp, #36
    IDCT9_BODY

    ldr   r10, [sp, #164]       @ xPrev
    ldr   r11, [sp, #160]       @ y
    movs  r9, #0                @ mOut
    ldr   r0, [sp, #152]
    ldr   r1, [sp, #156]
    orrs  r0, r0, r1
    bne   .Lslow_win

    @ ---- fast window path: btCurr == 0 && btPrev == 0 ----
    FAST_WIN 0, 0x0b27eb5c, 0x42aace8b, 0xc2e92724
    FAST_WIN 1, 0x2120fb83, 0x47311c28, 0xc95f619a
    FAST_WIN 2, 0x36185aee, 0x4a868feb, 0xd0859d8c
    FAST_WIN 3, 0x496af3e2, 0x4c913b51, 0xd8243ea0
    FAST_WIN 4, 0x5a82799a, 0x4d413ccc, 0xe0000000
    FAST_WIN 5, 0x68d9f964, 0x4c913b51, 0xe7dbc161
    FAST_WIN 6, 0x7401e4c1, 0x4a868feb, 0xef7a6275
    FAST_WIN 7, 0x7ba3751d, 0x47311c28, 0xf6a09e67
    FAST_WIN 8, 0x7f834ed0, 0x42aace8b, 0xfd16d8dd
    b     .Lafter_win

.Lslow_win:
    @ ---- WinPrevious(xPrev, xPrevWin, btPrev) ----
    ldr   r0, [sp, #164]        @ xPrev
    add.w r1, sp, #72           @ xPrevWin
    ldr   r2, [sp, #156]        @ btPrev
    cmp   r2, #2
    beq   .Lwp_short

    ldr   r3, =xmp3_imdctWin
    add.w r4, r2, r2, lsl #3    @ btPrev * 9
    add.w r4, r3, r4, lsl #4    @ &imdctWin[btPrev][0]
    add.w r4, r4, #72           @ wpLo = row + 18
    add.w r5, r4, #68           @ wpHi = wpLo + 17
    mov   r6, r0                @ xp
    mov   r7, r1                @ xpwLo
    add.w r8, r1, #68           @ xpwHi
    movs  r9, #9
.Lwp_loop:
    ldr   r10, [r6], #4         @ x
    ldr   r11, [r4], #4         @ wLo
    ldr   r12, [r5], #-4        @ wHi
    smull lr, r2, r10, r11
    str   r2, [r7], #4
    smull lr, r2, r10, r12
    str   r2, [r8], #-4
    subs  r9, r9, #1
    bne   .Lwp_loop
    b     .Lwp_done

.Lwp_short:
    ldr   r10, =xmp3_imdctWin + 288   @ &imdctWin[2][0]
    @ xPrevWin[0] = M(wp[6], xp[2]) + M(wp[0], xp[6])
    ldr   r2, [r0, #8]
    ldr   r3, [r10, #24]
    smull lr, r2, r2, r3
    ldr   r4, [r0, #24]
    ldr   r3, [r10, #0]
    smull lr, r4, r4, r3
    adds  r2, r2, r4
    str   r2, [r1, #0]
    @ [1] = M(wp[7], xp[1]) + M(wp[1], xp[7])
    ldr   r2, [r0, #4]
    ldr   r3, [r10, #28]
    smull lr, r2, r2, r3
    ldr   r4, [r0, #28]
    ldr   r3, [r10, #4]
    smull lr, r4, r4, r3
    adds  r2, r2, r4
    str   r2, [r1, #4]
    @ [2] = M(wp[8], xp[0]) + M(wp[2], xp[8])
    ldr   r2, [r0, #0]
    ldr   r3, [r10, #32]
    smull lr, r2, r2, r3
    ldr   r4, [r0, #32]
    ldr   r3, [r10, #8]
    smull lr, r4, r4, r3
    adds  r2, r2, r4
    str   r2, [r1, #8]
    @ [3] = M(wp[9], xp[0]) + M(wp[3], xp[8])
    ldr   r2, [r0, #0]
    ldr   r3, [r10, #36]
    smull lr, r2, r2, r3
    ldr   r4, [r0, #32]
    ldr   r3, [r10, #12]
    smull lr, r4, r4, r3
    adds  r2, r2, r4
    str   r2, [r1, #12]
    @ [4] = M(wp[10], xp[1]) + M(wp[4], xp[7])
    ldr   r2, [r0, #4]
    ldr   r3, [r10, #40]
    smull lr, r2, r2, r3
    ldr   r4, [r0, #28]
    ldr   r3, [r10, #16]
    smull lr, r4, r4, r3
    adds  r2, r2, r4
    str   r2, [r1, #16]
    @ [5] = M(wp[11], xp[2]) + M(wp[5], xp[6])
    ldr   r2, [r0, #8]
    ldr   r3, [r10, #44]
    smull lr, r2, r2, r3
    ldr   r4, [r0, #24]
    ldr   r3, [r10, #20]
    smull lr, r4, r4, r3
    adds  r2, r2, r4
    str   r2, [r1, #20]
    @ [6] = M(wp[6], xp[5])
    ldr   r2, [r0, #20]
    ldr   r3, [r10, #24]
    smull lr, r2, r2, r3
    str   r2, [r1, #24]
    @ [7] = M(wp[7], xp[4])
    ldr   r2, [r0, #16]
    ldr   r3, [r10, #28]
    smull lr, r2, r2, r3
    str   r2, [r1, #28]
    @ [8] = M(wp[8], xp[3])
    ldr   r2, [r0, #12]
    ldr   r3, [r10, #32]
    smull lr, r2, r2, r3
    str   r2, [r1, #32]
    @ [9] = M(wp[9], xp[3])
    ldr   r2, [r0, #12]
    ldr   r3, [r10, #36]
    smull lr, r2, r2, r3
    str   r2, [r1, #36]
    @ [10] = M(wp[10], xp[4])
    ldr   r2, [r0, #16]
    ldr   r3, [r10, #40]
    smull lr, r2, r2, r3
    str   r2, [r1, #40]
    @ [11] = M(wp[11], xp[5])
    ldr   r2, [r0, #20]
    ldr   r3, [r10, #44]
    smull lr, r2, r2, r3
    str   r2, [r1, #44]
    @ [12..17] = 0
    movs  r2, #0
    str   r2, [r1, #48]
    str   r2, [r1, #52]
    str   r2, [r1, #56]
    str   r2, [r1, #60]
    str   r2, [r1, #64]
    str   r2, [r1, #68]

.Lwp_done:
    @ ---- slow window loop (general window type) ----
    ldr   r0, [sp, #152]        @ btCurr
    ldr   r3, =xmp3_imdctWin
    add.w r4, r0, r0, lsl #3
    add.w r12, r3, r4, lsl #4   @ wp = &imdctWin[btCurr][0]
    ldr   r11, [sp, #160]       @ y base
    movs  r9, #0                @ mOut
    add.w r5, r11, #2176        @ yHi ptr = y + 17*NBANDS*4
    ldr   r10, [sp, #164]       @ xPrev ptr
    add.w r4, sp, #32           @ xBuf even ptr (desc)
    ldr   r6, =.Lxmp3_c18 + 32         @ cp = &c18[8]
    add.w r7, sp, #72           @ xPrevWin low ptr
    add.w r8, sp, #140          @ xPrevWin high ptr
    mov   r0, r12               @ wp low ptr
    add.w r1, r12, #68          @ wp high ptr
    movs  r2, #0
    str   r2, [sp, #168]        @ i = 0
.Lslow_loop:
    ldr   r2, [r4, #36]         @ xo = xBuf[9 + i]
    ldr   r3, [r6], #-4         @ c  = c18[8 - i]
    smull lr, r2, r3, r2        @ xo = MULSHIFT32(c, xo)
    ldr   r3, [r4], #-4         @ xe = xBuf[i]
    asrs  r3, r3, #2            @ xe >>= 2
    sub.w lr, r3, r2            @ d = xe - xo
    add.w r3, r3, r2            @ xe + xo
    str   r3, [r10], #4         @ xPrev[i] = xe + xo
    ldr   r3, [r0], #4          @ wp[i]
    smull r2, r3, lr, r3        @ hi r3 = MULSHIFT32(d, wp[i])
    ldr   r2, [r7], #4          @ xPrevWin[i]
    add.w r3, r3, r2
    lsls  r3, r3, #2            @ yLo
    str   r3, [r11], #128       @ y[i * NBANDS]
    ABS_OR r3
    ldr   r3, [r1], #-4         @ wp[17 - i]
    smull r2, r3, lr, r3        @ hi r3 = MULSHIFT32(d, wp[17 - i])
    ldr   r2, [r8], #-4         @ xPrevWin[17 - i]
    add.w r3, r3, r2
    lsls  r3, r3, #2            @ yHi
    str   r3, [r5], #-128       @ y[(17 - i) * NBANDS]
    ABS_OR r3
    ldr   r2, [sp, #168]
    adds  r2, r2, #1
    str   r2, [sp, #168]
    cmp   r2, #9
    bne   .Lslow_loop

.Lafter_win:
    @ ---- FreqInvertRescale(y, xPrev, blockIdx, es) ----
    ldr   r0, [sp, #148]        @ es
    cbnz  r0, .Lfir_es
    @ es == 0: frequency invert only if blockIdx odd
    ldr   r1, [sp, #144]
    tst   r1, #1
    beq   .Ldone
    ldr   r2, [sp, #160]        @ y
    add.w r2, r2, #128          @ &y[1]
    .rept 9
    ldr   r3, [r2]
    negs  r3, r3
    str.w r3, [r2], #128
    add.w r2, r2, #128
    .endr
    b     .Ldone

.Lfir_es:
    @ es > 0 (1..7): clip, rescale, and invert if blockIdx odd
    mov   r1, r0                @ r1 = es
    rsb.w r6, r0, #31           @ r6 = n = 31 - es
    @ mask = 0xFFFFFFFF >> (es + 1) = (1 << n) - 1
    mvn   r7, #0                @ 0xFFFFFFFF
    add.w r2, r0, #1
    lsr.w r7, r7, r2
    ldr   r4, [sp, #160]        @ y ptr
    ldr   r5, [sp, #164]        @ xPrev ptr
    movs  r8, #9                @ 9 pairs
    ldr   r2, [sp, #144]        @ blockIdx
    tst   r2, #1
    bne   .Lfir_odd
.Lfir_even_loop:
    ldr   r0, [r4]
    CLIP  r0, r6, r7
    lsl.w r0, r0, r1
    str.w r0, [r4], #128
    ABS_OR r0
    ldr   r0, [r4]
    CLIP  r0, r6, r7
    lsl.w r0, r0, r1
    str.w r0, [r4], #128
    ABS_OR r0
    ldr   r0, [r5]
    CLIP  r0, r6, r7
    lsl.w r0, r0, r1
    str   r0, [r5], #4
    subs  r8, r8, #1
    bne   .Lfir_even_loop
    b     .Ldone
.Lfir_odd:
    ldr   r0, [r4]
    CLIP  r0, r6, r7
    lsl.w r0, r0, r1
    str.w r0, [r4], #128
    ABS_OR r0
    ldr   r0, [r4]
    negs  r0, r0
    CLIP  r0, r6, r7
    lsl.w r0, r0, r1
    str.w r0, [r4], #128
    ABS_OR r0
    ldr   r0, [r5]
    CLIP  r0, r6, r7
    lsl.w r0, r0, r1
    str   r0, [r5], #4
    subs  r8, r8, #1
    bne   .Lfir_odd

.Ldone:
    mov   r0, r9
    add   sp, sp, #176
    pop   {r4-r11, pc}
    .size xmp3_IMDCT36, .-xmp3_IMDCT36

    .ltorg
    .section .rodata
    .align 2
.Lxmp3_c18:
    .word 0x7f834ed0, 0x7ba3751d, 0x7401e4c1, 0x68d9f964, 0x5a82799a
    .word 0x496af3e2, 0x36185aee, 0x2120fb83, 0x0b27eb5c
