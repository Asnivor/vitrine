; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Acorn Systems 2, 3 and 4, with the 40-column teletext card: 4K in the place of the disk
; operating system, whose second half alone is the System 2's 2K. The rows of the screen:
;   0      the title
;   2      the 1K of memory at 0 and the video card's, tested before there is a stack
;   3      the memory cards, a figure for each 8K from $2000
;   4      the 6845: its cursor's registers written and read again
;   5      the 8271 disk chip, and the loops counted while it seeks: the processor's speed. A System 2 has none
;   7-14   teletext: colours, backgrounds, flashing, double height, both kinds of graphics, held graphics
;   16-18  every character
;   20     the keys as they are pressed, a full stop for one that has no character
; LOOPS, in the memory at 0, goes up all the time. The machine has no sound.
        cpu 6502
VIDEO   equ $0400
CRTC    equ $0800
KEYS    equ $0E21               ; the INS8154's port B: bit 7 is low while a key is down


        org $F800
        include "parts.asm"

start:
        include "first.asm"
        ldx #$FF
        txs
        tya
        pha
        lda #hi(VIDEO)
        ldx #4
        jsr pages
        pha
        lda #' '
        ldx #0
.clear: sta VIDEO,x
        sta VIDEO+$100,x
        sta VIDEO+$200,x
        sta VIDEO+$300,x
        inx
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

        ldx #lo(VIDEO+2*40+20)
        ldy #hi(VIDEO+2*40+20)
        jsr at
        ldx #lo(t_video)
        ldy #hi(t_video)
        jsr print
        pla
        jsr verdict
        ldx #lo(VIDEO+2*40+9)
        ldy #hi(VIDEO+2*40+9)
        jsr at
        pla
        jsr verdict

        ldx #lo(VIDEO+4*40+6)
        ldy #hi(VIDEO+4*40+6)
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

        ldx #lo(VIDEO+9*40+1)   ; the graphics, three rows of them, and every character
        ldy #hi(VIDEO+9*40+1)
        jsr at
        lda #$20
        jsr run
        ldx #lo(VIDEO+10*40+1)
        ldy #hi(VIDEO+10*40+1)
        jsr at
        lda #$60
        jsr run
        ldx #lo(VIDEO+11*40+2)
        ldy #hi(VIDEO+11*40+2)
        jsr at
        lda #$60
        jsr run
        ldx #lo(VIDEO+16*40+1)
        ldy #hi(VIDEO+16*40+1)
        jsr at
        lda #$20
        jsr run
        ldx #lo(VIDEO+17*40+1)
        ldy #hi(VIDEO+17*40+1)
        jsr at
        lda #$40
        jsr run
        ldx #lo(VIDEO+18*40+1)
        ldy #hi(VIDEO+18*40+1)
        jsr at
        lda #$60
        jsr run

        ldx #lo(VIDEO+5*40+5)   ; the disk card, if there is one
        ldy #hi(VIDEO+5*40+5)
        jsr at
        lda $F000
        cmp #$DC
        bne .none
        jsr disk
        jmp .cards
.none:  ldx #lo(t_none)
        ldy #hi(t_none)
        jsr print
.cards: ldx #lo(VIDEO+3*40+6)   ; this is what takes a while
        ldy #hi(VIDEO+3*40+6)
        jsr at
        jsr cards
        ldx #lo(l_done)
        ldy #hi(l_done)
        jsr labels

        ldx #lo(VIDEO+20*40+5)
        ldy #hi(VIDEO+20*40+5)
        jsr at
        lda #0
        sta DOWN
        sta LOOPS
        sta LOOPS+1
keys:   inc LOOPS
        bne .look
        inc LOOPS+1
.look:  lda KEYS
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

; 32 characters from A on
run:    ldx #32
        sta COUNT
.next:  lda COUNT
        jsr put
        inc COUNT
        dex
        bne .next
        rts

; COS's own numbers, for 25 rows of 40, and the cursor where the keys go
c_table: db $3F,$28,$33,$44,$1E,$02,$19,$1B,$03,$12,$72,$13,$04,$00,hi(VIDEO+20*40+5),lo(VIDEO+20*40+5)

l_rows: dw VIDEO
        db $06,"VITRINE TEST ROM - ACORN SYSTEMS 2-4",0
        dw VIDEO+2*40
        db "MAIN RAM",0
        dw VIDEO+3*40
        db "CARDS",0
        dw VIDEO+4*40
        db "CRTC",0
        dw VIDEO+5*40
        db "DISK",0
        dw VIDEO+7*40
        db $01,"RED",$02,"GREEN",$03,"YELLOW",$04,"BLUE",$05,"PINK",$06,"CYAN",$07,"WHITE",0
        dw VIDEO+8*40
        db $04,$1D,$03,"BACKGROUND ",$1C,$08,"FLASH",$09,"STEADY",$18,"HIDDEN",0
        dw VIDEO+9*40
        db $11,0
        dw VIDEO+10*40
        db $12,0
        dw VIDEO+11*40
        db $13,$1A,0
        dw VIDEO+12*40
        db $1E,$16,$7F,$11,$12,$13,$14,$15,$16,$17,$19,$35,$1A,$11,$12,$13,0
        dw VIDEO+13*40
        db $0D,$05,"DOUBLE HEIGHT",$0C,"PLAIN",0
        dw VIDEO+14*40
        db $0D,$05,"DOUBLE HEIGHT",$0C,"PLAIN",0
        dw VIDEO+20*40
        db "KEYS",0
        dw 0
l_done: dw VIDEO+23*40
        db "DONE",0
        dw 0
t_video: db "VIDEO RAM ",0
t_none: db "NONE",0

nothing: rti

        org $F000
        db $DC                  ; only a machine with a disk card has this half of the ROM
        include "disk.asm"

        org $FFFA
        dw diskend,start,nothing
