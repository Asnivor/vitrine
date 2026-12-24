; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The disk controller's 6504, for every board. The 68000 sees its memory and leaves an order in the first byte, which is
; cleared when it is done. Order 1 adds two bytes and interrupts; 2 ends the interrupt; 3 keeps the memory from the
; 68000 for 640 us. No drive is touched. The lines are at 0810
; on the later board and at 0410 on the first one, and each ignores the other's.
        cpu 6502
order equ 0
first equ 1
second equ 2
sum equ 3
version equ $18         ; where Apple's has its number too
        org $1000
start:  sei
        cld
        ldx #$FF
        txs
        lda #0
        sta order
        sta sum
        lda #$51
        sta version
        lda $081D       ; ready
        lda $041D
loop:   lda order
        beq loop
        cmp #2
        beq quiet
        cmp #3
        beq lock
        cmp #1
        bne done
        clc
        lda first
        adc second
        sta sum
        lda $081F
        lda $041F
        jmp done
lock:   lda $0819
        lda $0419
        ldx #0
.wait:  dex
        bne .wait
        lda $0818
        lda $0418
        jmp done
quiet:  lda $081E
        lda $041E
done:   lda #0
        sta order
        beq loop
        org $1FFA
        dw start,start,start
