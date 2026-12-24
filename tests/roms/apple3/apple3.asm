; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Apple III: 4K in the place of the machine's own. It needs no disk. The screen says:
;   line 0      the title
;   line 2      the RAM that is always there: 0000 to 1FFF, A000 to BFFF, C500 to C7FF and D000 to EFFF
;   line 3      how many banks can be switched in; bank 0 is tested whole, and 2K of each of the others
;   line 4      a read through a pointer with an X byte, from bank 1
;   line 6      loops in a frame: 1 MHz, 1 MHz without the picture, 2 MHz, 2 MHz without the picture
;   line 7      loops until a VIA's timer interrupts after 5000 cycles
;   line 8      the clock chip's month, day and hour
;   line 10     all sixteen colours, each on its opposite
;   lines 13-   each key's code and the modifiers with it, until ESC; then line 22, RESET's interrupts, and DONE
; Between them come the loudspeaker, the bell, a ramp from the converter, all sixteen settings of the picture's switches
; and the smooth scrolling.
        cpu 6502
PTR     equ $00                 ; variables
SCR     equ $02                 ; where the next character goes
FROM    equ $04
UNTIL   equ $05
FAULT   equ $06
BANKS   equ $07
TICKS   equ $08
RESETS  equ $09
CODE    equ $0A
COUNT   equ $0B                 ; two bytes
RET     equ $0D                 ; two bytes
SAVED   equ $0F

KBD     equ $C000
MODKEYS equ $C008
STROBE  equ $C010
SPEAKER equ $C030
BELL    equ $C040
SWITCH  equ $C050
CLOCK   equ $C070
SMOOTH  equ $C0D8
LETTERS equ $C0DA
SCROLL  equ $C0E0
ZPAGE   equ $FFD0               ; the first VIA: the zero page, and the environment
ENV     equ $FFDF
SOUND   equ $FFE0               ; the second: the converter, and the bank
TIMERL  equ $FFE4
TIMERH  equ $FFE5
ACR     equ $FFEB
PCR     equ $FFEC
FLAGS   equ $FFED
ENABLE  equ $FFEE
BANK    equ $FFEF
FAST    equ $77                 ; devices, picture, RESET, the plain stack and the ROM
SLOW    equ $F7
DARK    equ $57                 ; 2 MHz without the picture
BLANKED equ $10                 ; the flag of the vertical blank's beginning

        org $F000
start:  sei
        cld
        ldx #$FF
        txs
        stx $FFD2               ; all of the first VIA's lines are outputs
        lda #DARK
        sta ENV
        stx $FFD3
        inx
        stx ZPAGE
        lda #$3F
        sta $FFE2
        lda #$40                ; bank 0, and not the Apple II
        sta BANK
        lda #$4F
        sta $FFE3
        stx ACR
        lda #BLANKED            ; the blank's flag is raised by a rising edge
        sta PCR

; ---- pages 0 and 1, before anything is kept in them ----
        ldy #0
.fill:  txa
        eor #$55
        sta $00,x
        eor #$FF
        sta $0100,x
        inx
        bne .fill
.check: txa
        eor #$55
        cmp $00,x
        bne .bad
        eor #$FF
        cmp $0100,x
        beq .good
.bad:   iny
.good:  inx
        bne .check
        sty FAULT
        stx RESETS

        lda #$02
        ldy #$20
        jsr ram
        lda #$A0
        ldy #$C0
        jsr ram
        lda #$C5
        ldy #$C8
        jsr ram
        lda #$D0
        ldy #$F0
        jsr ram
        jsr clear               ; the test has been over the screen's page
        jsr letters
        lda #FAST
        sta ENV

        ldx #0
        jsr say
        db "VITRINE APPLE III TEST ROM",0
        ldx #2
        jsr say
        db "SYSTEM RAM ",0
        jsr verdict

; ---- the banks: those that aren't fitted repeat others, so the lowest number is written last ----
        ldx #14
.write: txa
        ora #$40
        sta BANK
        stx $2000
        dex
        bpl .write
        inx
        stx BANKS
.read:  txa
        ora #$40
        sta BANK
        cpx $2000
        bne .other
        inc BANKS
.other: inx
        cpx #15
        bne .read
        lda #DARK
        sta ENV
        ldx #0
.each:  txa
        pha
        ora #$40
        sta BANK
        ldy #$28                ; the page after the last
        txa
        bne .part
        ldy #$A0
.part:  lda #$20
        jsr ram
        pla
        tax
        inx
        cpx BANKS
        bne .each
        lda #FAST
        sta ENV
        ldx #3
        jsr say
        db "BANKS ",0
        lda BANKS
        jsr hex
        jsr space
        jsr verdict

; ---- the X byte: in pages 18 to 1F a pointer has a third, 0C00 away ----
        lda #$41
        sta BANK
        lda #$A6
        sta $2105
        lda #$40
        sta BANK
        lda #$1A
        sta ZPAGE
        lda #$05
        sta $10
        lda #$01
        sta $11
        lda #$81                ; bank 1, from 0000
        sta $1611
        ldy #0
        lda ($10),y
        sty $1611
        sty ZPAGE
        cmp #$A6
        beq .same
        inc FAULT
.same:  ldx #4
        jsr say
        db "X BYTE ",0
        jsr verdict

; ---- speeds ----
        ldx #6
        jsr say
        db "LOOPS ",0
        ldx #0
.speed: txa
        pha
        lda speeds,x
        sta ENV
        jsr blank
        jsr loops
        pla
        tax
        inx
        cpx #4
        bne .speed
        lda #FAST
        sta ENV

        ldx #7
        jsr say
        db "TIMER ",0
        lda #0
        sta TICKS
        sta COUNT
        sta COUNT+1
        jsr blank
        lda #$C0
        sta ENABLE
        lda #lo(5000)
        sta TIMERL
        lda #hi(5000)
        sta TIMERH
        cli
.tick:  inc COUNT
        bne .low
        inc COUNT+1
.low:   lda TICKS
        beq .tick
        sei
        lda #$7F
        sta ENABLE
        jsr count

        ldx #8
        jsr say
        db "CLOCK ",0
        ldx #7                  ; month, day; then the hour
        jsr clock
        ldx #6
        jsr clock
        ldx #4
        jsr clock

; ---- sound ----
        ldx #2
.tone:  ldy #0
.wave:  bit SPEAKER
        lda pitch,x
.wait:  sec
        sbc #1
        bne .wait
        iny
        bne .wave
        dex
        bpl .tone
        bit BELL
        ldx #10
        jsr frames
        ldy #0
.ramp:  sty SOUND
        ldx #8
.hold:  dex
        bne .hold
        iny
        bne .ramp
        sty SOUND

; ---- the picture: bank 0 still has the RAM test's values. Then every setting of the four switches ----
        ldy #31                 ; two columns each, on line 10
.bar:   tya
        lsr a
        sta SAVED
        asl a
        asl a
        asl a
        asl a
        sta CODE
        lda #15
        sec
        sbc SAVED
        ora CODE
        sta $0900+$28,y         ; line 10 of the second page
        lda #$AB
        sta $0500+$28,y
        dey
        bpl .bar
        ldx #0
.mode:  jsr mode
        txa
        pha
        ldx #3
        jsr frames
        pla
        tax
        inx
        cpx #16
        bne .mode
        ldx #8
        jsr mode
        bit SMOOTH+1
        ldx #7
.line:  txa
        jsr bits
        db lo(SCROLL)
        txa
        pha
        ldx #1
        jsr frames
        pla
        tax
        dex
        bpl .line
        bit SMOOTH
        ldx #1                  ; the text in colour
        jsr mode

; ---- the keyboard ----
        ldx #12
        jsr say
        db "KEYS AND MODIFIERS",0
        ldx #13
.row:   txa
        pha
        jsr place
        lda #8
        sta SAVED
.key:   lda KBD
        bpl .key
        sta CODE
        lda MODKEYS
        pha
        bit STROBE
        lda CODE
        jsr hex
        pla
        jsr hex
        jsr space
        lda CODE
        cmp #$9B
        beq .end
        dec SAVED
        bne .key
        pla
        tax
        inx
        cpx #22
        bne .row
        ldx #13
        bne .row
.end:   pla
        ldx #22
        jsr say
        db "RESETS ",0
        lda RESETS
        jsr hex
        jsr say2
        db " DONE",0
.stop:  jmp .stop

; ---- subroutines ----
; Tests the RAM from page A to before page Y: its address's bytes mixed, and their opposites.
ram:    sta FROM
        sty UNTIL
        sta PTR+1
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
        cmp UNTIL
        bne .fill
        lda FROM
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
.bad:   inc FAULT
        bne .good
        dec FAULT
.good:  iny
        bne .check
        inc PTR+1
        lda PTR+1
        cmp UNTIL
        bne .check
        rts

; Both text pages: spaces, which are white on black.
clear:  ldx #0
.next:  lda #$A0
        sta $0400,x
        sta $0500,x
        sta $0600,x
        sta $0700,x
        lda #$F0
        sta $0800,x
        sta $0900,x
        sta $0A00,x
        sta $0B00,x
        inx
        bne .next
        rts

; The 128 characters, eight in each vertical blank, through the bytes of the text pages that no line has: at 78 of each
; 80, the first page has rows of dots and the second the characters they are for.
letters:
        bit LETTERS+1
        ldx #0                  ; the character
.eight: stx CODE
        lda #$78                ; the first four use the pieces 0 to 3, the others 4 to 7
        sta PTR
        lda #$04
        sta PTR+1
.piece: ldy #0
.byte:  lda CODE                ; which character: this one's four, by y's low bits
        sta SAVED
        lda PTR+1               ; four pieces on: the second four
        and #2
        asl a
        ora SAVED
        sta SAVED
        tya
        and #3
        ora SAVED
        sta SAVED
        pha
        lda PTR+1               ; its row: twice the piece's number, and one more in the second half
        and #1
        asl a
        asl a
        bit PTR
        bpl .even
        ora #2
.even:  cpy #4
        bcc .first
        ora #1
.first: sta COUNT
        lda SAVED               ; our letters are 32 to 95: the others repeat them
        sec
        sbc #32
        and #63
        sta SAVED
        lda #0
        sta FROM
        lda SAVED
        asl a
        asl a
        rol FROM
        asl a
        rol FROM
        adc COUNT
        adc #lo(font)
        sta COUNT
        lda FROM
        adc #hi(font)
        sta COUNT+1
        tya
        pha
        ldy #0
        lda (COUNT),y
        ldy #8                  ; the leftmost dot is bit 0 here
.turn:  asl a
        ror FROM
        dey
        bne .turn
        pla
        tay
        lda FROM
        and #$7F
        sta (PTR),y
        lda PTR+1               ; the second page is 0400 on
        clc
        adc #4
        sta PTR+1
        pla
        sta (PTR),y
        lda PTR+1
        sbc #3                  ; the carry is clear: 4 off
        sta PTR+1
        iny
        cpy #8
        bne .byte
        lda PTR
        eor #$80
        sta PTR
        bmi .again
        inc PTR+1
        lda PTR+1
        cmp #8
        beq .sent
.again: jmp .piece
.sent:  jsr blank
        jsr blank
        lda CODE
        clc
        adc #8
        tax
        bmi .done
        jmp .eight
.done:  bit LETTERS
        rts

; Waits for the next vertical blank to begin.
blank:  lda #BLANKED
        sta FLAGS
.wait:  lda FLAGS
        and #BLANKED
        beq .wait
        rts

frames: jsr blank
        dex
        bne frames
        rts

; Counts loops from a blank to the next, and prints them.
loops:  lda #BLANKED
        sta FLAGS
        lda #0
        sta COUNT
        sta COUNT+1
.next:  inc COUNT
        bne .low
        inc COUNT+1
.low:   lda FLAGS
        and #BLANKED
        beq .next
count:  lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex
        jmp space

; Prints the clock chip's register X, whose number goes where the zero page's does.
clock:  stx ZPAGE
        lda CLOCK
        ldx #0
        stx ZPAGE
        jsr hex
        jmp space

; Sets the four switches of the picture to the bits of X.
mode:   txa
        jsr bits
        db lo(SWITCH)
        rts

; Sets pairs of addresses in page C0 to the bits of A. The first pair's low byte follows the call. Keeps X.
bits:   sta SAVED
        pla
        sta RET
        pla
        sta RET+1
        inc RET
        bne .same
        inc RET+1
.same:  ldy #0
        lda #$C0
        sta PTR+1
        lda (RET),y
        sta PTR
        ldy #4                  ; the picture has four, the scrolling three
        cmp #lo(SWITCH)
        beq .count
        dey
.count: sty COUNT
.bit:   lsr SAVED
        lda #0
        rol a
        tay
        lda (PTR),y
        inc PTR
        inc PTR
        dec COUNT
        bne .bit
        lda RET+1
        pha
        lda RET
        pha
        rts

; The next character goes to the beginning of line X: eight of them 80 apart, three times 28 apart.
place:  txa
        and #7
        lsr a
        ora #4
        sta SCR+1
        lda #0
        ror a
        sta SCR
        txa
        lsr a
        lsr a
        lsr a
        tay
        lda SCR
.third: dey
        bmi .done
        clc
        adc #$28
        bne .third
.done:  sta SCR
        rts

; Prints what follows the call, on line X or from where the last one ended.
say:    jsr place
say2:   pla
        sta RET
        pla
        sta RET+1
.next:  inc RET
        bne .same
        inc RET+1
.same:  ldy #0
        lda (RET),y
        beq .done
        jsr put
        jmp .next
.done:  lda RET+1
        pha
        lda RET
        pha
        rts

; GOOD or FAULT, for what has been tested since the last.
verdict:
        lda FAULT
        bne .bad
        jsr say2
        db "GOOD",0
        rts
.bad:   jsr say2
        db "FAULT",0
        lda #0
        sta FAULT
        rts

hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #$0F
.digit: ora #$30
        cmp #$3A
        bcc put
        adc #6
        bne put
space:  lda #' '
put:    ora #$80                ; not inverse
        ldy #0
        sta (SCR),y
        inc SCR
        rts

irq:    pha
        lda TIMERL              ; which ends it
        inc TICKS
        pla
        rti

nmi:    inc RESETS
        rti

speeds: db SLOW,SLOW & $DF,FAST,DARK
pitch:  db 40,90,200

        include "../common/font.asm"

        ds $FFFA-$
        dw nmi,start,irq
