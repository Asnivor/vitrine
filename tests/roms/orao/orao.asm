; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Orao: 16K in the place of BASIC, which here is only a mark, and of the monitor. It
; writes:
;   where the RAM ends and whether it is good, with the picture's 8K; the RAM on the expansion connector, if any;
;   what an address without a key gives, and the tape when there is none;
;   that it has made four tones: two by writing to the output's address and two by reading from it;
;   the keyboard's twenty lines, each the last that wasn't F; and under it a picture of every byte.
; The machine has no interrupt and no timer: the tones' pitch is what shows the processor's speed.
        cpu 6502
PTR     equ $00                 ; variables, once page 0 is tested
SHAPE   equ $02
TEXT    equ $04
COLUMN  equ $06
ROW     equ $07
FAULT   equ $08                 ; bytes of RAM at fault, up to 255
END     equ $09                 ; the page after the RAM
LAST    equ $0A                 ; the page a test ends before
COUNT   equ $0B
COPY    equ $0C                 ; where the text goes in RAM as well, from page 3 on, for the test to read; page 0 is no copy
DRAWN   equ $0E                 ; the picture's RAM, at fault or not
SEEN    equ $10                 ; the keyboard's lines
PICTURE equ $60                 ; pages
EXPANSION equ $A0
OUTPUT  equ $8800
TAPE    equ $87FF
BASIC   equ $C000

        org $C000
        db "BASIC'S CHIP",0

        org $E000
start:  sei
        cld
        ldx #0                  ; page 0, with nothing but registers
        ldy #0
.zero:  txa
        eor #$55
        sta $00,x
        cmp $00,x
        bne .bad
        eor #$FF
        sta $00,x
        cmp $00,x
        beq .good
.bad:   ldy #1
.good:  inx
        bne .zero
        sty FAULT
        lda #$20                ; 8K or 24K
        sta END
        lda #$55
        sta $2000
        cmp $2000
        bne .first
        lda #$60
        sta END
.first: lda #1                  ; page 1 too, so there is no stack yet
        ldx END
        ldy #0
        jmp ram
tested: ldx #$FF
        txs
        lda FAULT
        pha
        lda #0
        sta FAULT
        lda #PICTURE
        ldx #$80
        ldy #1
        jmp ram
drawn:  lda FAULT
        pha
        jsr clear
        lda #0
        sta COPY
        lda #3
        sta COPY+1
        lda #lo(t_title)
        ldy #hi(t_title)
        jsr print
        lda END
        jsr hex
        lda #lo(t_zeros)
        ldy #hi(t_zeros)
        jsr print
        pla
        tax                     ; the picture's
        pla
        stx DRAWN
        jsr verdict
        lda #lo(t_picture)
        ldy #hi(t_picture)
        jsr print
        lda DRAWN
        jsr verdict

        lda #lo(t_expansion)
        ldy #hi(t_expansion)
        jsr print
        lda #0
        sta FAULT
        lda #$55
        sta $A000
        cmp $A000
        bne open
        lda #EXPANSION
        ldx #$C0
        ldy #2
        jmp ram
expanded:
        lda FAULT
        jsr verdict
        jmp no_key
open:   lda #lo(t_nothing)
        ldy #hi(t_nothing)
        jsr print
no_key:
        lda #lo(t_basic)
        ldy #hi(t_basic)
        jsr print
        lda #lo(BASIC)
        ldy #hi(BASIC)
        jsr print
        lda #lo(t_tape)
        ldy #hi(t_tape)
        jsr print
        lda TAPE
        jsr hex

; ---- four tones ----
        lda #lo(t_sound)
        ldy #hi(t_sound)
        jsr print
        ldx #200
        jsr by_writing
        ldx #100
        jsr by_writing
        ldx #150
        jsr by_reading
        ldx #75
        jsr by_reading

; ---- every byte, in the picture's lowest quarter ----
        ldx #0
        ldy #0
.bytes: txa
        sta $7800,x
        eor #$FF
        sta $7900,x
        tya
        sta $7A00,x
        iny
        inx
        bne .bytes

        ldx #19
        lda #$F0
.none:  sta SEEN,x
        dex
        bpl .none
        lda #lo(t_done)
        ldy #hi(t_done)
        jsr print

        lda #0
        sta COPY+1
keys:   lda #15
        sta ROW
        lda #6
        sta COLUMN
        ldx #0
.line:  lda key_low,x
        sta PTR
        lda key_high,x
        sta PTR+1
        ldy #0
        lda (PTR),y
        and #$F0
        cmp #$F0
        beq .idle
        sta SEEN,x
.idle:  lda SEEN,x
        lsr a
        lsr a
        lsr a
        lsr a
        jsr digit
        inx
        cpx #20
        bne .line
        jmp keys

; 256 half waves, X loops of 5 cycles each
by_writing:
        ldy #0
.half:  sta OUTPUT
        txa
.wait:  dex
        bne .wait
        tax
        dey
        bne .half
        rts
by_reading:
        ldy #0
.half:  lda OUTPUT
        txa
.wait:  dex
        bne .wait
        tax
        dey
        bne .half
        rts

; Tests the pages from A up to X, each cell with a value of its address and with its opposite. It uses no stack, and
; goes on where Y says.
ram:    sty COUNT
        sta PTR+1
        sta SHAPE
        stx LAST
        ldy #0
        sty PTR
.fill:  tya
        eor PTR+1
        eor #$55
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        lda PTR+1
        cmp LAST
        bne .fill
        lda SHAPE
        sta PTR+1
.check: tya
        eor PTR+1
        eor #$55
        cmp (PTR),y
        bne .bad
        eor #$FF
        sta (PTR),y
        cmp (PTR),y
        beq .good
.bad:   lda #1
        sta FAULT
.good:  iny
        bne .check
        inc PTR+1
        lda PTR+1
        cmp LAST
        bne .check
        lda COUNT
        beq .to_tested
        cmp #1
        beq .to_drawn
        jmp expanded
.to_tested:
        jmp tested
.to_drawn:
        jmp drawn

clear:  lda #PICTURE
        sta PTR+1
        lda #0
        sta PTR
        sta COLUMN
        sta ROW
        tay
.byte:  sta (PTR),y
        iny
        bne .byte
        inc PTR+1
        bpl .byte               ; up to 8000
        rts

; the text at YA, up to a 0
print:  sta TEXT
        sty TEXT+1
        ldy #0
.next:  lda (TEXT),y
        beq .done
        jsr putc
        iny
        bne .next
.done:  rts

verdict:
        cmp #0
        bne .fault
        lda #lo(t_good)
        ldy #hi(t_good)
        bne print
.fault: lda #lo(t_fault)
        ldy #hi(t_fault)
        bne print

hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr digit
        pla
        and #$0F
digit:  ora #$30
        cmp #$3A
        bcc putc
        adc #6
; The character A at the cursor, or the next line for a 10. X and Y are kept. A character's line is 32 bytes after the
; one above, and its leftmost dot is bit 0.
putc:   jsr copy
        cmp #10
        bne .shown
        lda #0
        sta COLUMN
        inc ROW
        rts
.shown: sta SHAPE
        txa
        pha
        tya
        pha
        lda SHAPE
        sec
        sbc #32
        ldy #0
        sty SHAPE+1
        asl a
        asl a
        rol SHAPE+1
        asl a
        rol SHAPE+1
        clc
        adc #lo(font)
        sta SHAPE
        lda SHAPE+1
        adc #hi(font)
        sta SHAPE+1
        lda COLUMN
        sta PTR
        lda ROW
        clc
        adc #PICTURE
        sta PTR+1
.line:  lda (SHAPE),y
        sty COUNT
        ldx #8
.dot:   asl a
        ror LAST
        dex
        bne .dot
        lda LAST
        ldy #0
        sta (PTR),y
        lda PTR
        clc
        adc #32
        sta PTR
        ldy COUNT
        iny
        cpy #8
        bne .line
        inc COLUMN
        pla
        tay
        pla
        tax
        rts

; A to the copy; it is kept too
copy:   sta SHAPE
        lda COPY+1
        beq .none
        tya
        pha
        ldy #0
        lda SHAPE
        sta (COPY),y
        pla
        tay
        inc COPY
        bne .none
        inc COPY+1
.none:  lda SHAPE
        rts

key_low: db $FC,$FD,$FA,$FB,$F6,$F7,$EE,$EF,$DE,$DF,$BE,$BF,$7E,$7F,$FE,$FF,$FE,$FF,$FE,$FF
key_high: db $87,$87,$87,$87,$87,$87,$87,$87,$87,$87,$87,$87,$87,$87,$86,$86,$85,$85,$83,$83

t_title: db "VITRINE TEST ROM - ORAO",10,10,"RAM 0000 TO ",0
t_zeros: db "00 ",0
t_picture: db 10,"PICTURE AT 6000 ",0
t_expansion: db 10,"A000 ",0
t_nothing: db "NOTHING",0
t_basic: db 10,"C000 ",0
t_tape: db 10,"NO TAPE: ",0
t_sound: db 10,"SOUND: FOUR TONES",0
t_done: db 10,10,"DONE",0
t_good: db "GOOD",0
t_fault: db "FAULT",0

        include "../common/font.asm"

nothing: rti

        org $FFFA
        dw nothing
        dw start
        dw nothing
