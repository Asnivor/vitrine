; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What both RISC processors can do: each result is compared, and r30 has the number that were wrong. The program that
; takes this in ends it. It changes r0 to r5 and r30.
        moveq #0,r30
; add
        movei #$12345678,r0
        movei #$0FEDCBA8,r2
        add r2,r0
        movei #$22222220,r1
        cmp r1,r0
        jr eq,.good0
        nop
        addq #1,r30
.good0:
; the carry
        movei #$FFFFFFFF,r0
        moveq #5,r3
        addq #1,r0
        moveq #3,r2
        addc r2,r3
        move r3,r0
        movei #$00000009,r1
        cmp r1,r0
        jr eq,.good1
        nop
        addq #1,r30
.good1:
; the borrow
        moveq #5,r0
        moveq #9,r3
        subq #7,r0
        moveq #1,r2
        subc r2,r3
        move r3,r0
        movei #$00000007,r1
        cmp r1,r0
        jr eq,.good2
        nop
        addq #1,r30
.good2:
; without flags
        moveq #0,r0
        subqt #1,r0
        addqt #32,r0
        movei #$0000001F,r1
        cmp r1,r0
        jr eq,.good3
        nop
        addq #1,r30
.good3:
; mult
        movei #$1234,r0
        movei #$FFFF,r2
        mult r2,r0
        movei #$1233EDCC,r1
        cmp r1,r0
        jr eq,.good4
        nop
        addq #1,r30
.good4:
; imult
        movei #$FFFE,r0
        moveq #3,r2
        imult r2,r0
        movei #$FFFFFFFA,r1
        cmp r1,r0
        jr eq,.good5
        nop
        addq #1,r30
.good5:
; a sum of products
        movei #100,r0
        movei #200,r2
        movei #300,r3
        movei #$FFFC,r4
        imultn r0,r2
        imacn r3,r4
        resmac r0
        movei #$00004970,r1
        cmp r1,r0
        jr eq,.good6
        nop
        addq #1,r30
.good6:
; div
        movei #1000000,r0
        moveq #7,r2
        div r2,r0
        movei #$00022E09,r1
        cmp r1,r0
        jr eq,.good7
        nop
        addq #1,r30
.good7:
; shlq
        movei #$12345678,r0
        shlq #4,r0
        movei #$23456780,r1
        cmp r1,r0
        jr eq,.good8
        nop
        addq #1,r30
.good8:
; shrq
        movei #$92345678,r0
        shrq #4,r0
        movei #$09234567,r1
        cmp r1,r0
        jr eq,.good9
        nop
        addq #1,r30
.good9:
; sharq
        movei #$92345678,r0
        sharq #4,r0
        movei #$F9234567,r1
        cmp r1,r0
        jr eq,.good10
        nop
        addq #1,r30
.good10:
; sh to the left
        movei #$12345678,r0
        movei #-8,r2
        sh r2,r0
        movei #$34567800,r1
        cmp r1,r0
        jr eq,.good11
        nop
        addq #1,r30
.good11:
; sha to the right
        movei #$92345678,r0
        moveq #8,r2
        sha r2,r0
        movei #$FF923456,r1
        cmp r1,r0
        jr eq,.good12
        nop
        addq #1,r30
.good12:
; ror
        movei #$12345678,r0
        moveq #8,r2
        ror r2,r0
        movei #$78123456,r1
        cmp r1,r0
        jr eq,.good13
        nop
        addq #1,r30
.good13:
; rorq
        movei #$12345678,r0
        rorq #4,r0
        movei #$81234567,r1
        cmp r1,r0
        jr eq,.good14
        nop
        addq #1,r30
.good14:
; abs
        movei #-5,r0
        abs r0
        movei #$00000005,r1
        cmp r1,r0
        jr eq,.good15
        nop
        addq #1,r30
.good15:
; neg
        moveq #1,r0
        neg r0
        movei #$FFFFFFFF,r1
        cmp r1,r0
        jr eq,.good16
        nop
        addq #1,r30
.good16:
; not
        movei #$0F0F0F0F,r0
        not r0
        movei #$F0F0F0F0,r1
        cmp r1,r0
        jr eq,.good17
        nop
        addq #1,r30
.good17:
; and, or, xor
        movei #$FF00FF00,r0
        movei #$0FF00FF0,r2
        movei #$11111111,r3
        and r2,r0
        or r3,r0
        xor r2,r0
        movei #$10E110E1,r1
        cmp r1,r0
        jr eq,.good18
        nop
        addq #1,r30
.good18:
; bits
        moveq #0,r0
        bset #31,r0
        bset #4,r0
        bclr #31,r0
        movei #$00000010,r1
        cmp r1,r0
        jr eq,.good19
        nop
        addq #1,r30
.good19:
; btst
        moveq #8,r3
        moveq #1,r0
        btst #3,r3
        jr ne,.set
        nop
        moveq #2,r0
.set:
        movei #$00000001,r1
        cmp r1,r0
        jr eq,.good20
        nop
        addq #1,r30
.good20:
; cmpq
        movei #-3,r3
        moveq #1,r0
        cmpq #-3,r3
        jr eq,.same
        nop
        moveq #2,r0
.same:
        movei #$00000001,r1
        cmp r1,r0
        jr eq,.good21
        nop
        addq #1,r30
.good21:
; the other registers
        movei #$CAFE1234,r0
        moveta r0,r5
        moveq #0,r0
        movefa r5,r0
        movei #$CAFE1234,r1
        cmp r1,r0
        jr eq,.good22
        nop
        addq #1,r30
.good22:
; a jump's next instruction
        moveq #1,r0
        jr .over
        addq #2,r0
        addq #4,r0
.over:
        movei #$00000003,r1
        cmp r1,r0
        jr eq,.good23
        nop
        addq #1,r30
.good23:
