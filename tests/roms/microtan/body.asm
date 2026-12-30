; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The program of the Microtan 65's test ROMs, 2K at most, wherever it is put. The rows of the screen:
;   0      the title
;   1      the pages 0 and 1, and the screen's 512 bytes
;   2-3    the TANEX's and the TANRAM's memory
;   4      the ROMs from $C000 to $F7FF, a letter for each 2K: R is one of ours
;   5-6    the TANEX's two 6522s: a latch read back, and the loops until a timer interrupts, 20000 cycles later
;   7      its 6551
;   8      the sound board's two AYs, and that they and the sound latch have sounded
;   9      the loops until the NMI that the monitor uses to run one instruction
;   10-13  every character, and then all of them as blocks
;   14     the keypad's four columns or the keyboard's last code; the first 6522's port B, and the stick at A
;   15     the codes of the keyboard's last keys as they came
VARS    equ $E0
COUNT   equ $F0
IRQS    equ $F2
KEEP    equ $F3
TYPED   equ $F4
IDLE    equ $C0
SEEN    equ $D0
SCREEN  equ $0200
AY      equ $BC00
LATCH   equ $BC04
VIA0    equ $BFC0
ACIA    equ $BFD0
VIA1    equ $BFE0
BLOCKS_ON equ $BFF0             ; when read; when written, the keyboard's interrupt is done with
STEP    equ $BFF1
COLUMNS equ $BFF2
KEYBOARD equ $BFF3              ; when written, the blocks are off
RAM_SKIP equ 0
LINES   equ 6
PER_ROW equ 10
KEYROW  equ 14

start:  sei
        cld
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1            ; the screen itself is the text
        sta KEYBOARD
        lda #hi(SCREEN)
        ldx #hi(SCREEN)+2
        jsr region
        sta KEEP
        ldx #0
        lda #' '
.clear: sta SCREEN,x
        sta SCREEN+$100,x
        inx
        bne .clear
        jsr say
        db 0,0,"VITRINE TEST ROM - MICROTAN 65",0
        jsr say
        db 0,1,"RAM 0000 ",0
        pla
        jsr verdict
        jsr then
        db "  0200 ",0
        lda KEEP
        jsr verdict
        jsr say
        db 0,2,"RAM 0400 ",0
        lda #$04
        ldx #$20
        jsr memory
        jsr say
        db 0,3,"RAM 2000 ",0
        lda #$20
        ldx #$BC
        jsr memory

        jsr say
        db 0,4,"ROMS ",0
        lda #0
        sta PTR
        lda #$C0
.rom:   sta PTR+1
        ldy #31
.same:  lda (PTR),y
        cmp start,y
        bne .none
        dey
        bpl .same
        lda #'R'
        db $2C
.none:  lda #'.'
        jsr putc
        lda PTR+1
        clc
        adc #8
        cmp #$F8
        bne .rom

        ldx #0                  ; VIA0
        lda #5
        jsr via
        ldx #VIA1-VIA0
        lda #6
        jsr via

        jsr say
        db 0,7,"6551 ",0
        lda #$1E
        sta ACIA+3
        eor ACIA+3
        jsr there

        jsr say
        db 0,8,"AY ",0
        ldx #0
        jsr sound
        ldx #2
        jsr sound
        ldy #0                  ; and the latch
        ldx #0
.wave:  tya
        sta LATCH
.half:  dex
        bne .half
        dey
        bne .wave

        jsr say
        db 0,9,"NMI ",0
        lda #0
        sta IRQS
        tax
        sta STEP
.step:  inx                     ; five cycles for a loop
        ldy IRQS
        beq .step
        txa
        jsr hex

        ldx #127
.characters: txa
        sta SCREEN+10*32,x
        dex
        bpl .characters
        lda BLOCKS_ON
        ldx #63
.blocks: txa
        asl a
        asl a
        sta SCREEN+12*32,x
        dex
        bpl .blocks
        sta KEYBOARD
        jsr say
        db 28,9,"DONE",0
        lda #0
        sta TYPED
        sta BLOCKS_ON
        jmp keys

; the keyboard's strobe: its code goes on the last row
between: lda KEYBOARD
        bpl .none
        sta BLOCKS_ON
        and #$7F
        ldx TYPED
        sta SCREEN+15*32,x
        inx
        txa
        and #31
        sta TYPED
.none:  rts
scan:   cpx #4
        bcs .stick
        lda key_columns,x
        sta COLUMNS
        lda KEYBOARD
        and #$7F
        rts
.stick: beq .port
        lda VIA0+15
        rts
.port:  lda VIA0
        rts

; the 6522 at X from the first, on row A
via:    sta ROW
        stx KEEP
        lda #0
        sta COLUMN
        jsr then
        db "6522 ",0
        ldx KEEP
        lda #$5A
        sta VIA0+6,x
        eor VIA0+6,x
        jsr there
        bne .out
        jsr then
        db " LOOPS ",0
        lda #$C0
        sta VIA0+14,x
        lda #lo(20000-2)
        sta VIA0+4,x
        lda #hi(20000-2)
        sta VIA0+5,x
        lda #0
        sta COUNT
        sta COUNT+1
        sta IRQS
        cli
.loop:  inc COUNT
        bne .low
        inc COUNT+1
        beq .over
.low:   lda IRQS
        beq .loop
.over:  sei
        lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex
.out:   rts

; A is 0 if the chip answered; it is kept, with Z
there:  pha
        beq .good
        jsr then
        db "NONE",0
        jmp .end
.good:  jsr then
        db "GOOD",0
.end:   pla
        rts

; the AY at AY+X: a register read back, and a tone with an envelope
sound:  stx KEEP
        ldy #12
.set:   tya
        sta AY,x
        lda ay_table,y
        sta AY+1,x
        dey
        bpl .set
        lda #2
        sta AY,x
        lda AY+1,x
        eor #$5A
        jsr there
        lda #' '
        jsr putc
        ldx #100
.wait:  dey
        bne .wait
        dex
        bne .wait
        ldx KEEP
        lda #7
        sta AY,x
        lda #$FF
        sta AY+1,x
        rts

glyph:  tay                     ; 32 bytes a row
        lda ROW
        asl a
        asl a
        asl a
        asl a
        asl a
        ora COLUMN
        tax
        lda ROW
        cmp #8
        tya
        bcs .lower
        sta SCREEN,x
        rts
.lower: sta SCREEN+$100,x
        rts

nmi:    inc IRQS
        rti
irq:    pha
        lda VIA0+4
        lda VIA1+4
        sta BLOCKS_ON
        inc IRQS
        pla
        rti

key_columns: db 1,2,4,8
ay_table: db $80,$01,$5A,$02,$F0,$00,$0C,$30,$0F,$10,$0C,$00,$10

        include "../common/say6502.asm"
        include "../common/keys6502.asm"
