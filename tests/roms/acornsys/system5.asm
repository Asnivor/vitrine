; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Acorn System 5, with the 80-column card: 8K in the place of the disk operating system.
; The rows of the screen:
;   0      the title
;   2      the 1K of memory at 0 and the video card's 2K, tested before there is a stack or a picture
;   3      the memory cards, a figure for each 8K from $2000
;   4      the 6845: its cursor's registers written and read again
;   5      the 8271 disk chip, and the loops counted while it seeks
;   6      loops counted between two interrupts of the 6522's first timer, 10 ms apart
;   8-9    all 128 characters
;   11     the keys as they are pressed, a full stop for one that has no character and a # for BLANK
; LOOPS, in the memory at 0, goes up all the time. The machine has no sound.
        cpu 6502
VIDEO   equ $1000
CRTC    equ $1840
VIA     equ $0E00

        org $E000
        include "parts.asm"
        include "disk.asm"

start:
        include "first.asm"
        ldx #$FF
        txs
        tya
        pha
        lda #hi(VIDEO)
        ldx #8
        jsr pages
        pha
        lda #hi(VIDEO)
        sta MEMORY+1
        ldy #0
        sty MEMORY
        ldx #8
        lda #' '
.clear: sta (MEMORY),y
        iny
        bne .clear
        inc MEMORY+1
        dex
        bne .clear
        ldx #15
.crtc:  stx CRTC
        lda c_table,x
        sta CRTC+1
        dex
        bpl .crtc
        ldx #lo(l_rows)
        ldy #hi(l_rows)
        jsr labels

        ldx #lo(VIDEO+2*80+24)
        ldy #hi(VIDEO+2*80+24)
        jsr at
        pla
        jsr verdict
        ldx #lo(VIDEO+2*80+9)
        ldy #hi(VIDEO+2*80+9)
        jsr at
        pla
        jsr verdict

        ldx #lo(VIDEO+4*80+5)
        ldy #hi(VIDEO+4*80+5)
        jsr at
        ldx #14                 ; the cursor's place, which the 6845 gives back
        stx CRTC
        lda c_table+14
        eor CRTC+1
        sta COUNT
        inx
        stx CRTC
        lda c_table+15
        eor CRTC+1
        ora COUNT
        jsr verdict

        ldx #0
.all:   txa
        sta VIDEO+8*80,x
        inx
        bpl .all

        ldx #lo(VIDEO+5*80+5)
        ldy #hi(VIDEO+5*80+5)
        jsr at
        jsr disk

        ldx #lo(VIDEO+6*80+6)
        ldy #hi(VIDEO+6*80+6)
        jsr at
        lda #0
        sta TICKS
        sta COUNT
        sta COUNT+1
        sta VIA+3               ; port A is the keyboard's
        sta VIA+12
        lda #$40                ; the first timer over and over
        sta VIA+11
        lda #lo(19998)
        sta VIA+4
        lda #hi(19998)
        sta VIA+5
        lda #$C0
        sta VIA+14
        cli
        lda TICKS
.sync:  cmp TICKS
        beq .sync
        lda TICKS
.loop:  inc COUNT
        bne .low
        inc COUNT+1
.low:   cmp TICKS
        beq .loop
        sei
        lda #$7F
        sta VIA+14
        jsr count

        ldx #lo(VIDEO+3*80+6)
        ldy #hi(VIDEO+3*80+6)
        jsr at
        jsr cards
        ldx #lo(l_done)
        ldy #hi(l_done)
        jsr labels

        ldx #lo(VIDEO+11*80+5)
        ldy #hi(VIDEO+11*80+5)
        jsr at
        lda #2                  ; forget what CA1 did until now
        sta VIA+13
        lda #0
        sta DOWN
        sta LOOPS
        sta LOOPS+1
keys:   inc LOOPS
        bne .look
        inc LOOPS+1
.look:  lda VIA+13
        and #2
        beq .code
        sta VIA+13
        lda #'#'
        jsr put
.code:  lda VIA+15              ; port A without its handshake, so that CA1's flag stays
        bpl .down
        lda #0
        sta DOWN
        beq keys
.down:  ldx DOWN
        bne keys
        inc DOWN
        cmp #' '
        bcc .dot
        cmp #$7F
        bne .put
.dot:   lda #'.'
.put:   jsr put
        jmp keys

at:     stx SCREEN
        sty SCREEN+1
        rts

tick:   pha
        lda VIA+4               ; which ends the timer's interrupt
        inc TICKS
        pla
        rti

; Acorn's own numbers, for 25 rows of 80, and the cursor where the keys go
c_table: db $7F,$50,$66,$62,$1E,$02,$19,$1B,$40,$09,$68,$09,$10,$00,hi(VIDEO+11*80+5),lo(VIDEO+11*80+5)

l_rows: dw VIDEO
        db "VITRINE TEST ROM - ACORN SYSTEM 5",0
        dw VIDEO+2*80
        db "MAIN RAM      VIDEO RAM ",0
        dw VIDEO+3*80
        db "CARDS",0
        dw VIDEO+4*80
        db "CRTC",0
        dw VIDEO+5*80
        db "DISK",0
        dw VIDEO+6*80
        db "LOOPS      A TIMER INTERRUPT",0
        dw VIDEO+11*80
        db "KEYS",0
        dw 0
l_done: dw VIDEO+24*80
        db "DONE",0
        dw 0

        org $FFFA
        dw diskend,start,tick
