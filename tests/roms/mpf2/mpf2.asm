; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the MPF-II and the TK2000: 16K at C000, of which the first page can't be seen (the I/O is
; there) and is the disk card's own ROM. The tests are below D000, where the TK2000's extra memory can't cover them. It
; writes:
;   where the RAM ends and whether it is good; the RAM under the ROM; the TK2000 II's extra 64K; the disk card;
;   the keyboard's port without a key, that it has made two tones and moved the tape output, and printed a line;
;   the keyboard's eight lines and CONTROL's, each the last that wasn't 0; and under it every byte as a picture.
; Space shows the second page of the picture while it is down, and CONTROL shows either without colour.
        cpu 6502
PTR     equ $00                 ; variables, once page 0 is tested
SHAPE   equ $02
TEXT    equ $04
COLUMN  equ $06
ROW     equ $07
FAULT   equ $08                 ; not 0 if any RAM is at fault
END     equ $09                 ; the page after the RAM
LAST    equ $0A                 ; the page a test ends before
COUNT   equ $0B
COPY    equ $0C                 ; where the text goes in RAM as well, for the test to read; page 0 is no copy
SAVE    equ $0E
SEEN    equ $10                 ; the keyboard's lines
STUB    equ $0600               ; what must run from RAM
PICTURE equ $20                 ; the picture's page
KEYLINE equ $C000
CONTACT equ $C010

        org $C000
        db "CARD",$A5           ; what the disk card shows at C100
        ds $100-5

        org $C100
        db "ROM",$A5

        org $C200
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
        ldx #$C0                ; 16K comes round again
        lda #$55
        sta $0800
        lda #$AA
        sta $4800
        cmp $0800
        bne .whole
        ldx #$40
.whole: stx END
        lda #1                  ; page 1 too, so there is no stack yet
        jmp ram
tested: ldx #$FF
        txs
        lda FAULT
        pha
        lda $C050
        lda $C054
        lda #$20
        jsr clear
        lda END
        cmp #$40
        beq .one
        lda #$A0
        jsr clear
.one:   lda #PICTURE
        sta SAVE
        lda #0
        sta COLUMN
        sta ROW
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
        jsr verdict

; ---- the RAM under the ROM: a page at a time, from the bottom ----
        lda #lo(t_under)
        ldy #hi(t_under)
        jsr print
        lda END
        cmp #$40
        beq .none
        ldx #0
.copy:  lda stub,x
        sta STUB,x
        inx
        cpx #stub_end-stub
        bne .copy
        jsr STUB
        jsr verdict
        jmp extra
.none:  jsr nothing

; ---- the extra 64K: four blocks, each with two pieces at D000 and one at E000 ----
extra:  lda #lo(t_extra)
        ldy #hi(t_extra)
        jsr print
        lda #0
        sta FAULT
        bit $C084
        bit $C081
        bit $C081
        lda $D800
        eor #$FF
        sta $D800
        cmp $D800
        beq .there
        bit $C080
        jsr nothing
        jmp card
.there: ldx #3
.fill:  lda $C084,x             ; each piece gets a mark of its own
        lda $C089
        lda $C089
        txa
        ora #$10
        sta $D800
        sta $DFFF
        lda $C081
        lda $C081
        txa
        ora #$20
        sta $D800
        sta $DFFF
        ora #$40
        sta $E000
        sta $FFFF
        dex
        bpl .fill
        ldx #3
.check: lda $C084,x
        lda $C08A               ; reads the RAM, and writes nothing
        txa
        ora #$10
        sta SAVE
        lda #$FF
        sta $D800
        lda SAVE
        cmp $D800
        bne .bad
        cmp $DFFF
        bne .bad
        lda $C082
        txa
        ora #$20
        cmp $D800
        bne .bad
        cmp $DFFF
        bne .bad
        ora #$40
        cmp $E000
        bne .bad
        cmp $FFFF
        beq .good
.bad:   inc FAULT
.good:  dex
        bpl .check
        lda $C083               ; the ROM, with the RAM written
        lda $C083
        lda #$77
        sta $D800
        cmp $D800
        bne .rom
        inc FAULT
.rom:   lda $C082
        cmp $D800               ; which A no longer is
        lda $D800
        cmp #$77
        beq .written
        inc FAULT
.written:
        lda $C080
        lda #PICTURE
        sta SAVE
        lda FAULT
        jsr verdict

; ---- the disk card, with its ROM at C100 ----
card:   lda #lo(t_card)
        ldy #hi(t_card)
        jsr print
        lda $C100
        cmp #'C'
        bne .none
        lda $C104
        eor #$A5
        jsr verdict
        jmp port
.none:  jsr nothing

port:   lda #lo(t_port)
        ldy #hi(t_port)
        jsr print
        lda #$FF
        sta KEYLINE
        lda CONTACT
        jsr hex

; ---- two tones, the second on the tape output as well, and a line on the printer ----
        lda #lo(t_sound)
        ldy #hi(t_sound)
        jsr print
        ldy #0
.high:  bit $C030
        ldx #100
.wait:  dex
        bne .wait
        dey
        bne .high
.low:   bit $C030
        bit $C020
        ldx #200
.longer:
        dex
        bne .longer
        dey
        bne .low
        ldx #0
.paper: bit $C059
        lda t_paper,x
        beq .printed
        sta KEYLINE
        bit $C058
        inx
        bne .paper
.printed:

; ---- every byte, over the last two lines but one ----
        ldx #0
.bytes: txa
        sta $2A50,x
        eor #$FF
        sta $32D0,x
        inx
        cpx #40
        bne .bytes
        ldx #0                  ; and in colour: each pair of columns has its own pattern
.lines: lda #$22
        sta PTR+1
        lda #$50
        sta PTR
        ldy #4
.line:  sty COUNT
        ldy #0
.colour:
        tya
        lsr a
        lsr a
        and #7
        asl a
        tax
        lda colours,x
        sta (PTR),y
        iny
        lda colours+1,x
        sta (PTR),y
        iny
        cpy #40
        bne .colour
        lda PTR+1
        clc
        adc #4
        sta PTR+1
        ldy COUNT
        dey
        bne .line

        lda END                 ; the second page's words
        cmp #$40
        beq .same
        lda #0
        sta COPY+1
        sta COLUMN
        lda #12
        sta ROW
        lda #$A0
        sta SAVE
        lda #lo(t_second)
        ldy #hi(t_second)
        jsr print
        lda #PICTURE
        sta SAVE
.same:  ldx #8
        lda #0
.none:  sta SEEN,x
        dex
        bpl .none
        lda #0
        sta COLUMN
        lda #9
        sta ROW
        lda #6
        sta COPY+1
        lda #lo(t_done)
        ldy #hi(t_done)
        jsr print

        lda #0
        sta COPY+1
keys:   lda #11
        sta ROW
        lda #0
        sta COLUMN
        ldx #0
        lda #1
.line:  pha
        sta KEYLINE
        lda CONTACT
        and #$3F
        beq .idle
        sta SEEN,x
.idle:  jsr shown
        pla
        asl a
        inx
        cpx #8
        bne .line
        lda #0
        sta KEYLINE
        bit $C05F
        lda CONTACT
        bit $C05E
        and #$3F
        beq .colour
        sta SEEN+8
        bit $C051
        jmp .control
.colour:
        bit $C050
.control:
        jsr shown
        lda #4                  ; Space is on the third line
        sta KEYLINE
        lda CONTACT
        lsr a
        bcs .second
        bit $C054
        jmp keys
.second:
        bit $C055
        jmp keys
shown:  lda SEEN,x
        jsr hex
        lda #' '
        jmp putc

; Tests the pages from A up to X, each cell with a value of its address and with its opposite. It uses no stack.
ram:    sta PTR+1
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
        jmp tested

; Run at STUB: 0 in A if the RAM from C200 up is good.
stub:   lda #0
        sta PTR
        sta COUNT
        bit $C05B
        lda #$C2
        sta PTR+1
        ldy #0
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        bne .fill
        lda #$C2
        sta PTR+1
.check: tya
        eor PTR+1
        cmp (PTR),y
        beq .good
        inc COUNT
.good:  iny
        bne .check
        inc PTR+1
        bne .check
        bit $C05A
        lda COUNT
        rts
stub_end:

; the 8K from page A
clear:  sta PTR+1
        clc
        adc #$20
        sta LAST
        lda #0
        sta PTR
        tay
.byte:  sta (PTR),y
        iny
        bne .byte
        inc PTR+1
        ldx PTR+1
        cpx LAST
        bne .byte
        rts

nothing:
        lda #lo(t_nothing)
        ldy #hi(t_nothing)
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
; The character A at the cursor on the page SAVE, or the next line for a 10. X and Y are kept.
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
        asl a                   ; eight lines a character
        asl a
        rol SHAPE+1
        asl a
        rol SHAPE+1
        clc
        adc #lo(shapes)
        sta SHAPE
        lda SHAPE+1
        adc #hi(shapes)
        sta SHAPE+1
        lda ROW                 ; the Apple II's order of lines
        and #7
        lsr a
        ora SAVE
        sta PTR+1
        lda #0
        ror a
        sta PTR
        lda ROW
        lsr a
        lsr a
        lsr a
        tax
        lda PTR
.third: dex
        bmi .placed
        clc
        adc #40
        bne .third
.placed:
        clc
        adc COLUMN
        sta PTR
        ldx #8
        ldy #0
.dots:  lda (SHAPE),y
        sty COUNT
        ldy #0
        sta (PTR),y
        ldy COUNT
        iny
        lda PTR+1
        clc
        adc #4
        sta PTR+1
        dex
        bne .dots
        inc COLUMN
        pla
        tay
        pla
        tax
        rts
copy:   pha
        lda COPY+1
        beq .none
        pla
        sty COUNT
        ldy #0
        sta (COPY),y
        ldy COUNT
        inc COPY
        bne .kept
        inc COPY+1
.kept:  rts
.none:  pla
        rts

; two bytes for two columns: black, violet, green, white, black, blue, orange, white
colours: db $00,$00,$55,$2A,$2A,$55,$7F,$7F,$80,$80,$D5,$AA,$AA,$D5,$FF,$FF

        org $D000
shapes: font 8, mirror
t_title: db "VITRINE TEST ROM - MPF-II AND TK2000",10,10,"RAM 0000 TO ",0
t_zeros: db "00 ",0
t_under: db 10,"RAM UNDER THE ROM ",0
t_extra: db 10,"EXTRA RAM ",0
t_card: db 10,"DISK CARD ",0
t_port: db 10,"C010 WITHOUT A KEY ",0
t_sound: db 10,"TWO TONES, TAPE OUTPUT, PRINTER",0
t_paper: db "VITRINE TEST ROM",13,10,0
t_second: db "THE SECOND PAGE",0
t_done: db "KEYS",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
t_nothing: db "NONE",0

        org $D800
        db "ROM"

        org $FFFA
        dw start,start,start
