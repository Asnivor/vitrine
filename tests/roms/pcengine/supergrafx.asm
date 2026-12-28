; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Exercise the two ST ports and both windows. Red crossbars at left, green
; uprights at right, a grid at the centre. Record the window mode in bank $fb.
        cpu huc6280
        org $e000
start:
        sei
        csh
        lda #$f8
        tam #2
        lda #$fb
        tam #4
        lda #$ff
        tam #1
        ldx #255
        txs
        stz $0402
        stz $0403
        tia palette,$0404,6
        stz abs:$0e
        jsr screen
        tia red,2,32
        lda #1
        sta abs:$0e
        jsr screen
        tia green,$12,32
        lda #$31
        sta abs:$08
        lda #$23
        sta abs:$09
        lda #$1f
        sta abs:$0a
        lda #1
        sta abs:$0b
        lda #$bf
        sta abs:$0c
        lda #1
        sta abs:$0d
        lda abs:$08
        sta $4000
        tii signature,$2000,3
idle:
        bra idle
screen:
        st0 #10
        st1 #2
        st2 #3
        st0 #11
        st1 #31
        st2 #4
        st0 #12
        st1 #2
        st2 #18
        st0 #13
        st1 #223
        st2 #0
        st0 #5
        st1 #128
        st2 #0
        st0 #0
        st1 #0
        st2 #0
        st0 #2
        ldy #4
        clx
fill:
        st1 #$80
        st2 #0
        dex
        bne fill
        dey
        bne fill
        st0 #0
        st1 #0
        st2 #8
        st0 #2
        rts
signature:
        db "SGX"
palette:
        dw $042,$03a,$18a
red:
        dw $ff,$ff
        ds 28,0
green:
        dw $c000,$c000,$c000,$c000,$c000,$c000,$c000,$c000
        ds 16,0
        org $fff6
        dw start,start,start,start,start
