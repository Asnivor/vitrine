; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Superboard II, the Challenger 1P and the UK101: 2K in the place of the monitor, and of
; BASIC's four chips. The characters are the VIC-20's (common/cbm_characters.asm). The UK101 has 64 columns and shows
; the first 32. The rows of the screen:
;   0      the title and the machine, which shows by where the 6850 answers and whether there are colours
;   1-3    the RAM, the screen's 1K, and the colours'
;   4      BASIC's chips, a letter for each: R is this ROM
;   5      the 6850, and the loops while it sends a byte
;   6      that the sounds have been made: the four bits of the keyboard's port, and the 630 board's tones
;   7-12   192 characters, on the Challenger in every colour
;   14     the keyboard's eight rows
; Before the text come the Challenger's other modes.
        cpu 6502
VARS    equ $E0
COUNT   equ $F0
KEEP    equ $F2
WIDE    equ $F3
SPOT    equ $F4
COLOUR  equ $F6
UK101   equ $F7
IDLE    equ $C0
SEEN    equ $D0
COPY    equ $0200
SCREEN  equ $D000
COLOURS equ $D400
MODE    equ $D800
KEYBOARD equ $DF00
ACIA    equ $F000
PITCH   equ $F7C0
BEEP    equ $F7E0
RAM_SKIP equ 0
LINES   equ 8
PER_ROW equ 10
KEYROW  equ 14

        org $F800
start:  sei
        cld
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1
        sta UK101
        sta COLOUR
        sta MODE
        lda #3
        sta ACIA
        lda #$11
        sta ACIA
        lda ACIA+2              ; the UK101's 6850 answers in all of the page
        cmp #$FF
        beq .thirty_two
        inc UK101
.thirty_two:
        lda #2
        ldx #$A0
        jsr extent
        pha
        tax
        lda #2
        jsr region
        sta KEEP
        pla
        sta WIDE
        pla
        ora KEEP
        pha
        lda WIDE
        pha
        lda #hi(SCREEN)
        ldx #hi(SCREEN)+4
        jsr region
        pha
        lda #hi(COLOURS)
        ldx #hi(COLOURS)+4
        jsr extent
        sta KEEP
        cmp #hi(COLOURS)
        beq .plain
        inc COLOUR
        ldx KEEP
        lda #hi(COLOURS)
        jsr region
        sta KEEP
        jsr modes
.plain: ldx #0
.clear: lda #' '
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        lda #2
        sta COLOURS,x
        sta COLOURS+$100,x
        sta COLOURS+$200,x
        sta COLOURS+$300,x
        inx
        bne .clear
        stx COPYTO
        lda #hi(COPY)
        sta COPYTO+1

        jsr say
        db 0,0,"VITRINE TEST ROM - ",0
        ldx #lo(t_uk101)
        ldy #hi(t_uk101)
        lda UK101
        bne .named
        ldx #lo(t_challenger)
        ldy #hi(t_challenger)
        lda COLOUR
        bne .named
        ldx #lo(t_superboard)
        ldy #hi(t_superboard)
.named: jsr print
        jsr say
        db 0,2,"SCREEN ",0
        pla
        jsr verdict
        jsr say
        db 0,1,"RAM 0000 TO ",0
        pla
        jsr hex
        jsr then
        db " ",0
        pla
        jsr verdict
        jsr say
        db 0,3,"COLOURS ",0
        lda COLOUR
        beq .none
        lda KEEP
        jsr verdict
        jmp .basic
.none:  jsr then
        db "NONE",0

.basic: jsr say
        db 0,4,"BASIC'S ROMS ",0
        lda #0
        sta PTR
        lda #$A0
.rom:   sta PTR+1
        ldy #31
.same:  lda (PTR),y
        cmp start,y
        bne .other
        dey
        bpl .same
        lda #'R'
        db $2C                  ; skips the next instruction
.other: lda #'.'
        jsr putc
        lda PTR+1
        clc
        adc #8
        cmp #$C0
        bne .rom

        jsr say
        db 0,5,"6850 LOOPS A BYTE ",0
        ldx #0
        ldy #0
        lda #$55                ; one that goes out, and one that waits for it
        jsr send
        jsr send
        lda #0
        sta COUNT
        sta COUNT+1
.byte:  inc COUNT
        bne .low
        inc COUNT+1
        beq .over
.low:   lda ACIA
        and #2
        beq .byte
.over:  lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex

        jsr say
        db 0,6,"SOUND: DONE",0
        lda #$10
        sta MODE
        ldy #0                  ; a staircase of sixteen steps
.stairs: tya
        asl a
        asl a
        sta KEYBOARD
        ldx #8
.step:  dex
        bne .step
        dey
        bne .stairs
        dec COUNT+1
        bit COUNT+1
        bmi .stairs_done
        jmp .stairs
.stairs_done:
        lda #2
        sta BEEP
        lda #$40
.tone:  sta PITCH
        ldx #0
        ldy #60
.wait:  dex
        bne .wait
        dey
        bne .wait
        clc
        adc #$40
        bne .tone
        sta BEEP
        lda #2
        ldx COLOUR
        beq .no_colour
        sta MODE

.no_colour:
        lda UK101               ; the seventh row's place
        beq .narrow
        ldx #191
.wide:  txa
        sta SCREEN+7*64,x
        dex
        cpx #$FF
        bne .wide
        beq .shown
.narrow: ldx #191
.next:  txa
        sta SCREEN+7*32,x
        and #15
        sta COLOURS+7*32,x
        dex
        cpx #$FF
        bne .next
.shown: jsr say
        db 0,13,"DONE",0
        jmp keys

between: rts
scan:   lda key_masks,x
        sta KEYBOARD
        nop
        lda KEYBOARD
        rts

send:   pha
.wait:  dex
        bne .look
        dey
        beq .never
.look:  lda ACIA
        and #2
        beq .wait
.never: pla
        sta ACIA+1
        rts

; the Challenger's four pictures: 32 and 64 columns, without colours and with them
modes:  ldx #0
.fill:  txa
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        sta COLOURS,x
        sta COLOURS+$200,x
        eor #$0F
        sta COLOURS+$100,x
        sta COLOURS+$300,x
        inx
        bne .fill
        lda #3
.mode:  sta MODE
        ldx #0
        ldy #60
.wait:  dex
        bne .wait
        dey
        bne .wait
        sec
        sbc #1
        bpl .mode
        lda #2
        sta MODE
        rts

glyph:  pha
        lda #0                  ; the row x 32, or x 64
        sta SPOT+1
        lda ROW
        ldx UK101
        beq .narrow
        asl a
.narrow: asl a
        asl a
        asl a
        asl a
        rol SPOT+1
        asl a
        rol SPOT+1
        ora COLUMN
        sta SPOT
        lda SPOT+1
        ora #hi(SCREEN)
        sta SPOT+1
        pla
        ldy #0
        sta (SPOT),y
nothing: rts

t_uk101: db "UK101",0
t_challenger: db "CHALLENGER",0
t_superboard: db "SUPERBOARD",0
key_masks: db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F

        include "../common/say6502.asm"
        include "../common/keys6502.asm"

        org $FFFA
        dw nothing
        dw start
        dw nothing
