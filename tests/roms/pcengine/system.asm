; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Test Unit Ready on an empty CD-ROM². Green for CHECK CONDITION, red on error.
        cpu huc6280
        org $e000
start:
        sei
        csh
        lda #$f8
        tam #2
        lda #$ff
        tam #1
        lda #$80
        tam #4
        ldx #255
        txs
        stz $0402
        stz $0403
        lda #$38
        sta $0404
        stz $0405
        lda #2
        sta $1804
        stz $1804
        stz $1800
        ldx #6
command:
        lda $1800
        cmp #$d0
        bne idle
        stz $1801
        jsr ack
        dex
        bne command
        lda $1800
        cmp #$d8
        bne idle
        lda $1801
        sta $2000
        cmp #2
        bne idle
        jsr ack
        lda $1800
        cmp #$f8
        bne idle
        jsr ack
        lda $1800
        bne idle
        tii signature,$4000,2
        stz $0402
        stz $0403
        lda #$c0
        sta $0404
        lda #1
        sta $0405
idle:
        bra idle
ack:
        lda #128
        sta $1802
        stz $1802
        rts
signature:
        db "CD"
        org $fff6
        dw start,start,start,start,start
