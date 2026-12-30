; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Apple II, II Plus, IIe, IIc and the machines made after them. The first 16K, $C000 to $FFFF, is what the
; processor sees; each machine's chips are parts of it. The second is the later IIcs' second bank, or the Laser 128's ports.
; It shows lo-res, hi-res, 80 columns and double hi-res where they are, plays three tones, and writes:
;   the processor; where the RAM ends and whether it is good, the language card's, the auxiliary RAM's;
;   the IIe's switches, read back; the loops counted in a frame, at each speed of the Laser 128EX; two paddles;
;   what is in each slot's page and in the 2K that the slots share; the IIc's second bank;
;   the IIc Plus's MIG, built-in drive and accelerator;
;   a Mockingboard in slot 4: its timers, their interrupt, its sound chips' registers, and a tone on each side;
;   a parallel card in slot 1: its program's moving pages, and its printer busy and ready;
;   a clock card in slot 5, asked as ProDOS asks it;
;   an 80-column card in slot 3, by its own program (columns.asm), whose screen shows for a moment;
;   the interrupts of the vertical blanking, the serial chip, the memory expansion, the EX/2's clock and drive bank;
;   letters inverse, flashing and plain; the three push buttons; and the code of each key.
        cpu 6502
PTR     equ $00                 ; variables, once page 0 is tested
TEXT    equ $02
CURSOR  equ $04
FAULT   equ $06
END     equ $07                 ; the page after the RAM
FIRST   equ $08
LAST    equ $09                 ; the page a test ends before
STAGE   equ $0A
KIND    equ $0B                 ; 0 a II or II Plus, 1 a IIe, 2 a IIc, 3 a Laser 128
COUNT   equ $0C
TICKS   equ $0E
SAVE    equ $0F
AUX     equ $10                 ; 0 none, 1 1K, 2 64K
SLOT    equ $11
KEYAT   equ $12
KEYROW  equ $13
CLONE   equ $14                 ; 0 none, 1 a China Education Computer, 2 a Franklin Ace 2200, 3 an Ace 500
STUBS   equ $0200               ; what must run from RAM
RESULT  equ $02F0
PLUS    equ $0900               ; and what does on a IIc Plus

MARK    equ $A5                 ; after the letter that names a part of the ROM

        org $C000
        db "J",0                ; which only the late Franklins can show
        org $C100
        db "I",MARK
        sta $CFFF               ; an Ace 500 shows this port's own part at $C800
        rts
        org $C200
        db "I",MARK
        org $C300
        db "I",MARK
        sta $CFFF               ; an Ace 500 shows this port's own part at $C800
        rts
        org $C400
        db "I",MARK
        org $C500
        db "I",MARK
        sta $CFFF               ; an Ace 500 shows this port's own part at $C800
        rts
        org $C600
        db "I",MARK
        org $C700
        db "I",MARK
        org $C800
        db "I",MARK
        org $D000
        db "D",MARK

        org $E000
start:  sei
        cld
        lda $C051
        lda $C054
        lda $C082               ; the ROM, not the language card
        ldy #0
        ldx #0                  ; page 0, with nothing but registers
.zero:  txa
        eor #$55
        sta $00,x
        cmp $00,x
        bne .bad
        eor #$FF
        sta $00,x
        cmp $00,x
        beq .good
.bad:   ldy #$80
.good:  inx
        bne .zero
        sty FAULT
        ldx #$C0
        lda #$55
        sta $4000
        sta $8000
        eor $8000
        beq .second
        ldx #$80
        lda #$55
.second:
        lda #$55
        eor $4000
        bne .small
        lda #$AA
        sta $4000
        eor $4000
        beq .whole
.small: ldx #$40
.whole: stx END
        lda #0
        sta STAGE
        lda #1                  ; page 1, so there is no stack yet
        ldx #2
        jmp ram
tested: ldx #$FF
        txs
        inc STAGE
        lda #2
        ldx END
        jsr ram
        lda FAULT
        pha
        ldx #0
.stubs: lda stubs,x
        sta STUBS,x
        inx
        cpx #stubs_end-stubs
        bne .stubs
        jsr model
        ldy #0                  ; what the II's scanner reads outside the picture, and an empty slot then shows
        sty PTR
        ldx #$10
.blank: stx PTR+1
        lda #$A0
.byte:  sta (PTR),y
        iny
        bne .byte
        inx
        cpx #$20
        bne .blank
        jsr clear
        ldx #0
        lda #lo(t_title)
        ldy #hi(t_title)
        jsr line
        ldx #1
        ldy KIND
        lda k_low,y
        pha
        lda k_high,y
        tay
        pla
        jsr line
        lda #0
        db $1A                  ; INC A on a 65C02, nothing on a 6502
        beq .nmos
        lda #lo(t_65c02)
        ldy #hi(t_65c02)
        bne .cpu
.nmos:  lda #lo(t_6502)
        ldy #hi(t_6502)
.cpu:   jsr print
        ldx #2
        lda #lo(t_ram)
        ldy #hi(t_ram)
        jsr line
        lda END
        jsr hex
        lda #lo(t_zeros)
        ldy #hi(t_zeros)
        jsr print
        pla
        jsr verdict
        jsr card
        jsr auxiliary
        jsr switches
        jsr basic
        jsr clone
        jsr pictures
        jsr speed
        jsr paddles
        jsr slots
        jsr ports

; ---- the letters, and the keys ----
        ldx #14
        jsr row
        ldy #0
.letters:
        tya
        and #$1F
        cpy #32
        bcs .shown
        sta (CURSOR),y          ; inverse
.shown: iny
        cpy #32
        bne .letters
        ldx #15
        jsr row
        ldy #0
.flash: tya
        ora #$40
        cpy #16
        bcc .put
        ora #$80
.put:   sta (CURSOR),y
        iny
        cpy #32
        bne .flash
        lda #230
        ldx #180
        jsr tone
        lda #150
        ldx #255
        jsr tone
        lda #90
        ldx #255
        jsr tone
        ldx #17
        lda #lo(t_keys)
        ldy #hi(t_keys)
        jsr line
        lda #18
        sta KEYROW
        lda #0
        sta KEYAT
        bit $C010
keys:   ldx #16
        lda #lo(t_buttons)
        ldy #hi(t_buttons)
        jsr line
        ldx #0
.button:
        lda $C061,x
        asl a
        lda #'0'
        adc #0
        jsr putc
        inx
        cpx #3
        bne .button
        lda $C000
        bpl keys
        bit $C010
        and #$7F
        pha
        ldx KEYROW
        jsr row
        lda CURSOR
        clc
        adc KEYAT
        sta CURSOR
        pla
        jsr hex
        lda KEYAT
        clc
        adc #3
        cmp #39
        bne .same
        ldx KEYROW
        inx
        cpx #24
        bne .next
        ldx #18
.next:  stx KEYROW
        lda #0
.same:  sta KEYAT
        jmp keys

; ---- which machine ----
model:  ldy #0
        sty CLONE
        ldx #4
.later: sta $C001               ; 80STORE reads back on a IIe and what followed it
        lda $C018
        bpl .found
        sta $C000
        lda $C018
        bmi .found
        dex
        bne .later
        iny
        sta $C003               ; ROM where others have auxiliary RAM
        ldx $8000
        lda $8001
        sta $C002
        cpx #'H'
        bne .ace
        cmp #MARK
        bne .ace
        inc CLONE
        bne .found
.ace:   sta $C006               ; the slots' pages, not the ROM's own
        lda $C101
        cmp #MARK
        beq .own
        sta $C079               ; an Ace 2200's ROM at $A000
        ldx $A000
        lda $A001
        sta $C078
        cpx #'R'
        bne .found
        cmp #MARK
        bne .found
        lda #2
        sta CLONE
        bne .found
.own:   iny
        lda $C100
        cmp #'I'                ; a IIc always shows its own
        beq .iic
        iny
        bne .found
.iic:   sta $C0BB               ; an Ace 500's window on its ROM
        ldx $C800
        lda $C801
        sta $C0BA
        cpx #'Z'
        bne .vbl
        cmp #MARK
        bne .vbl
        lda #3
        sta CLONE
.vbl:   sta $C07F               ; the vertical blanking's interrupt, which $C019 then shows
        sta $C05B
.found: sty KIND
        rts

; ---- the language card ----
card:   ldx #3
        lda #lo(t_card)
        ldy #hi(t_card)
        jsr line
        ldy #0
        jsr STUBS+lc-stubs
        lda RESULT
        cmp #2
        bne .there
        jmp none
.there: jmp verdict

; ---- the auxiliary RAM ----
auxiliary:
        ldx #0
        stx AUX
        ldx #4
        lda #lo(t_aux)
        ldy #hi(t_aux)
        jsr line
        lda CLONE
        cmp #1
        beq .none
        lda KIND
        bne .there
.none:  jmp none
.there: lda #0
        sta FAULT
        ldy #0
        sta $C009               ; its page 0 and stack, with nothing but registers
        ldx #0
.zero:  txa
        eor #$C3
        sta $00,x
        sta $0100,x
        cmp $00,x
        bne .bad
        cmp $0100,x
        beq .good
.bad:   iny
.good:  inx
        bne .zero
        sta $C008
        sty FAULT
        ldy #1
        lda $0400
        pha
        sta $C003               ; read and write it from page 2 on
        sta $C005
        lda #$55
        sta $0400
        lda #$AA
        sta $0800
        lda $0400
        cmp #$AA                ; 1K comes round again
        beq .size
        iny
.size:  sty AUX
        lda #4
        ldx #8
        cpy #1
        beq .test
        lda #2
        ldx #$C0
.test:  jsr ram
        sta $C002
        sta $C004
        pla
        lda AUX
        cmp #1
        beq .small
        lda #lo(t_64k)
        ldy #hi(t_64k)
        jsr print
        ldy #1                  ; and its part of the language card
        jsr STUBS+lc-stubs
        lda RESULT
        ora FAULT
        jmp verdict
.small: lda #lo(t_1k)
        ldy #hi(t_1k)
        jsr print
        lda FAULT
        jmp verdict

; ---- the switches, set and cleared and read back ----
switches:
        ldx #5
        lda #lo(t_switches)
        ldy #hi(t_switches)
        jsr line
        lda KIND
        bne .there
        jmp none
.there: lda #0
        sta FAULT
        ldx #0
.next:  ldy s_on,x              ; no variables between the two: one of them moves page 0
        sta $C000,y
        ldy s_read,x
        lda $C000,y
        ldy s_on,x
        dey
        sta $C000,y
        asl a
        bcs .set
        inc FAULT
.set:   ldy s_read,x
        lda $C000,y
        bpl .clear
        inc FAULT
.clear: inx
        cpx #10
        bne .next
        lda KIND
        cmp #2
        beq .text
.more:  ldy s_on,x              ; the IIc has its mouse in these places
        sta $C000,y
        ldy s_read,x
        lda $C000,y
        bmi .on
        inc FAULT
.on:    ldy s_on,x
        dey
        sta $C000,y
        ldy s_read,x
        lda $C000,y
        bpl .off
        inc FAULT
.off:   inx
        cpx #12
        bne .more
.text:  sta $C051
        lda FAULT
        jmp verdict
s_on:   db $01,$03,$05,$09,$0D,$0F,$55,$57,$53,$51,$07,$0B
s_read: db $18,$13,$14,$16,$1F,$1E,$1C,$1D,$1B,$1A,$15,$17

; ---- BASIC's first chip, or the Programmer's Aid ----
basic:  ldx #6
        lda #lo(t_basic)
        ldy #hi(t_basic)
        jsr line
        lda $D001
        cmp #MARK
        beq .there
        jmp none
.there: lda #0
        jmp verdict

; ---- what the machines have that weren't Apple's ----
clone:  lda CLONE
        beq .none
        ldx #13
        lda #lo(t_clone)
        ldy #hi(t_clone)
        jsr line
        ldx CLONE
        dex
        beq .cec
        dex
        bne .other
        jmp ace2200
.other: jmp ace500
.none:  lda KIND
        cmp #2
        bne .done
        ldx #0
.copy:  lda plus,x
        sta PLUS,x
        inx
        cpx #plus_end-plus
        bne .copy
        jsr PLUS
        cmp #$FF
        beq .done
        pha
        ldx #13
        lda #lo(t_disks)
        ldy #hi(t_disks)
        jsr line
        lda RESULT              ; the built-in drive's answers
        jsr hex
        lda RESULT+1            ; and an empty place's
        jsr hex
        pla
        jsr verdict
        lda #lo(t_fast)
        ldy #hi(t_fast)
        jsr print
        jmp fast
.done:  rts
.cec:   ldx #0                  ; the characters, a quarter at a time
.bank:  txa
        ora #$10
        jsr bank
        sta $C003
        lda $5FFF
        ldy $5FFE
        sta $C002
        cmp #MARK
        beq .good
        ldy #'-'
.good:  tya
        jsr putc
        inx
        inx
        inx
        inx
        cpx #16
        bne .bank
        lda #$30                ; the other ROM's first half
        jsr bank
        sta $C003
        lda $8000
        sta $C002
        jsr putc
        sta $C007               ; and its second
        lda $C100
        sta $C006
        jsr putc
        lda #$10                ; in colour
bank:   sta $C0B0
        sta $C600               ; the CEC-M's is here
        rts
; The IIc Plus's accelerator, which its own bit times: that changes every 512 cycles of 1 MHz.
fast:   lda #$5A
        sta $C05A
        sta $C05A
        sta $C05A
        sta $C05A
        lda #$80                ; no delays
        sta $C05E
        sta $C05B
        jsr .count
        txa
        pha
        lda #0
        sta $C05A
        jsr .count
        stx SAVE
        lda #0
        sta $C05E
        sta $C05B
        lda #$A5
        sta $C05A
        sta $C05B               ; the blanking's interrupt again, which the writes at $C05A turned off
        pla
        sec                     ; three times as many, or more
        sbc SAVE
        bcc .slow
        sbc SAVE
        bcc .slow
        sbc SAVE
        bcc .slow
        lda #0
        jmp verdict
.slow:  lda #1
        jmp verdict
.count: ldx #0
.high:  bit $C05B
        bmi .high
.low:   bit $C05B
        bpl .low
.more:  ldy #8
.delay: dey
        bne .delay
        inx
        bit $C05B
        bmi .more
        rts
ace2200:
        sta $C079
        lda $A000
        sta $C003               ; RAM again: it gives way to what is there now
        ldy $A000
        sta $C002
        sta $C078
        jsr putc
        cpy #'R'
        bne .ram
        lda #'?'
        jsr putc
.ram:   lda $C100               ; the ports' pages
        jsr putc
        lda $C600
        jsr putc
        lda $C800               ; which the disk's has claimed
        jsr putc
        bit $CFFF
print1: ldx #0                  ; a word to the printer
.byte:  lda t_title,x
        sta $C090
        inx
        cpx #7
        bne .byte
        rts
ace500: sta $C0BB
        lda $C800
        jsr putc
        jsr $C102
        lda $C800
        jsr putc
        jsr $C302
        lda $C800
        jsr putc
        jsr $C502
        lda $C800
        jsr putc
        sta $C0BA
        lda $C800
        jsr putc
        sta $C0B8               ; the other ports' programs
        lda $C100
        ldy $C200
        ldx $C400
        sta $C0B9
        sty SAVE
        jsr putc
        lda SAVE
        jsr putc
        txa
        jsr putc
        jmp print1

; ---- the pictures ----
pictures:
        lda #$20
        jsr fill
        sta $C057
        sta $C050
        sta $C053               ; four lines of the text under it
        ldx #30
        jsr wait
        sta $C052
        lda KIND
        beq .plain
        lda AUX
        cmp #2
        bne .plain
        sta $C005               ; the same with other bytes in the auxiliary RAM
        lda #$20
        jsr fill
        sta $C004
        sta $C07E               ; double hi-res
        sta $C05E
        sta $C00D
        ldx #30
        jsr wait
        sta $C05F
        sta $C00C
.plain: sta $C056               ; lo-res, of the text that is there
        ldx #20
        jsr wait
        sta $C051
        lda KIND
        beq .done
        sta $C001               ; 80 columns: the even ones from the auxiliary RAM
        sta $C055
        lda CLONE
        cmp #1                  ; there is no auxiliary RAM for them
        beq .written
        ldx #0
.wide:  txa
        ora #$80
        sta $0400,x
        sta $0500,x
        sta $0600,x
        inx
        cpx #120
        bne .wide
.written:
        sta $C054
        sta $C00D
        sta $C00F               ; and the other character set
        ldx #30
        jsr wait
        sta $C00C
        sta $C00E
        sta $C000
.done:  rts
fill:   sta PTR+1
        ldy #0
        sty PTR
.byte:  tya
        eor PTR+1
        ldx PTR+1
        cpx #$30
        bcc .put
        eor #$FF
.put:   sta (PTR),y
        iny
        bne .byte
        inc PTR+1
        lda PTR+1
        cmp #$40
        bne .byte
        rts

; ---- the speeds ----
speed:  ldx #7
        lda #lo(t_loops)
        ldy #hi(t_loops)
        jsr line
        lda KIND
        bne .there
        jmp none
.there: cmp #3
        bne .one
        lda #$80
        sta $C074
        jsr loops
        lda #$C0
        sta $C074
        jsr loops
        lda #0
        sta $C074
.one:   jsr loops
        rts
loops:  lda #0
        sta COUNT
        sta COUNT+1
        jsr frame
        lda KIND
        cmp #2
        beq .off
.on:    inc COUNT               ; the rest of the blanking, then the picture
        bne .same
        inc COUNT+1
.same:  bit $C019
        bpl .on
.shown: inc COUNT
        bne .same2
        inc COUNT+1
.same2: bit $C019
        bmi .shown
        bpl .write
.off:   sta $C070
.wait:  inc COUNT
        bne .same3
        inc COUNT+1
.same3: bit $C019
        bpl .wait
.write: lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex
        lda #' '
        jmp putc

; ---- two paddles ----
paddles:
        ldx #8
        lda #lo(t_paddles)
        ldy #hi(t_paddles)
        jsr line
        ldx #0
.next:  bit $C070
        ldy #0
.count: nop
        nop
        lda $C064,x
        bpl .end
        iny
        bne .count
        dey
.end:   tya
        jsr hex
        lda #' '
        jsr putc
.rest:  lda $C065               ; until both are done
        ora $C064
        bmi .rest
        inx
        cpx #2
        bne .next
        rts

; ---- the slots ----
slots:  ldx #9
        lda #lo(t_slots)
        ldy #hi(t_slots)
        jsr line
        ldx #$C1
.slot:  stx PTR+1
        lda #0
        sta PTR
        bit $CFFF               ; the last one lets go of $C800
        ldy #1
        lda (PTR),y
        ldy #0
        cmp #MARK
        bne .empty
        lda (PTR),y
        jsr putc
        jmp .shared
.empty: lda #'-'
        jsr putc
.shared:
        lda $C801
        cmp #MARK
        bne .bank
        lda $C800
        bne .named
.bank:  lda $CC01               ; the EX/2's slot 7 has RAM first
        cmp #MARK
        bne .nothing
        lda $CC00
        bne .named
.nothing:
        lda #'-'
.named: jsr putc
        lda #' '
        jsr putc
        ldx PTR+1
        inx
        cpx #$C8
        bne .slot
        bit $CFFF
        rts

; ---- what the IIc and the Laser 128 have built in ----
ports:  lda KIND
        cmp #2
        beq .iic
        bcs .there
        jmp mocking
.iic:   ldx #10
        lda #lo(t_bank)
        ldy #hi(t_bank)
        jsr line
        jsr STUBS+second-stubs
        lda RESULT
        cmp #'A'
        beq .two
        jsr none
        jmp .there
.two:   lda #0
        jsr verdict
.there: ldx #11
        lda #lo(t_irq)
        ldy #hi(t_irq)
        jsr line
        jsr frame
        lda #$5A                ; a IIc Plus at the normal speed
        sta $C05A
        sta $C05A
        sta $C05A
        sta $C05A
        lda #0
        sta $C05A
        lda #$A5
        sta $C05A
        sta $C05B
        lda #0
        sta TICKS
        sta $C0C7               ; the Laser's switch for it; the IIc's is on already
        sta $C070
        cli
        ldx #54                 ; four frames
        ldy #0
.delay: dey
        bne .delay
        dex
        bne .delay
        sei
        sta $C0C6
        lda TICKS
        sec
        sbc #4
        beq .right
        lda #1
.right: jsr verdict

        lda CLONE
        cmp #3
        bne .serial
        rts
.serial:
        ldx #12
        lda #lo(t_serial)
        ldy #hi(t_serial)
        jsr line
        lda #0
        sta FAULT
        sta $C099
        lda #$1E                ; 9600 baud
        sta $C09B
        lda #$0B
        sta $C09A
        cmp $C09A
        bne .wrong
        lda #$1E
        cmp $C09B
        beq .send
.wrong: inc FAULT
.send:  ldx #0
.byte:  lda t_title,x
        beq .sent
        sta $C098
        lda KIND
        cmp #3
        bne .busy
        lda t_title,x
        sta $C090               ; the Laser's parallel port as well
.busy:  lda $C099
        and #$10
        beq .busy
        inx
        cpx #7
        bne .byte
.sent:  lda FAULT
        jsr verdict

        lda #lo(t_expansion)
        ldy #hi(t_expansion)
        jsr print
        ldx #0
        lda KIND
        cmp #3
        bne .at
        ldx #$10
.at:    stx SAVE
        ldy #15                 ; a byte in each 64K, then how many are still there
.write: jsr where
        tya
        eor #$5A
        jsr put
        dey
        bpl .write
        ldy #15
        lda #0
        sta COUNT
.read:  jsr where
        jsr get
        sta COUNT+1
        tya
        eor #$5A
        cmp COUNT+1
        bne .other
        inc COUNT
.other: dey
        bpl .read
        lda COUNT
        jsr hex

        lda KIND
        cmp #3
        beq .laser
        rts
.laser: ldx #13
        lda #lo(t_clock)
        ldy #hi(t_clock)
        jsr line
        ldx #11                 ; the year, month and day
        jsr clock
        cmp #8
        bne .no_clock
        ldx #10
        jsr clock
        cmp #9
        bne .no_clock
        ldx #11
.digit: jsr clock
        jsr digit
        dex
        bpl .digit
        bmi .drive
.no_clock:
        jsr none
.drive: lda #lo(t_drive)
        ldy #hi(t_drive)
        jsr print
        bit $CFFF
        lda $C701
        cmp #MARK
        beq .bank
        jmp none
.bank:  lda #0
        sta FAULT
        lda #$10                ; as VTech's own ROM chooses it
        cmp $C0E8
        sta $C0ED
        lda $C700
        lda $CC00
        cmp #'1'
        beq .first
        inc FAULT
.first: lda #$30
        sta $CFF8
        lda $CC00
        cmp #'3'
        beq .cell
        inc FAULT
.cell:  lda #$96
        sta $CB55
        cmp $CB55
        beq .kept
        inc FAULT
.kept:  bit $CFFF
        lda FAULT
        jmp verdict
; the EX/2's clock: register X
clock:  bit $C078
        stx $C078
        lda $C078
        and #$0F
        rts
; the memory expansion's address: 0 in the 64K of number Y
where:  ldx SAVE
        lda #0
        sta $C0C0,x
        sta $C0C1,x
        tya
        sta $C0C2,x
        rts
put:    ldx SAVE                ; (not by an index: a read of the place moves it on)
        bne .laser
        sta $C0C3
        rts
.laser: sta $C0D3
        rts
get:    ldx SAVE
        bne .laser
        lda $C0C3
        rts
.laser: lda $C0D3
        rts

; ---- the parts ----
; Tests the pages from A up to X, each cell with a value of its address and with its opposite. The first time there is no
; stack: it goes on at `tested`.
ram:    sta FIRST
        sta PTR+1
        stx LAST
        ldy #0
        sty PTR
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        lda PTR+1
        cmp LAST
        bne .fill
        lda FIRST
        sta PTR+1
.check: tya
        eor PTR+1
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
        lda STAGE
        bne .back
        jmp tested
.back:  rts

; These run from RAM, and work wherever they are. They leave their answer in RESULT, as page 0 may be another one.
stubs:
second: sta $C028               ; the IIc's second bank: the letter at $C100
        lda $C100
        sta $C028
        sta RESULT
        rts
lc:     lda #2                  ; the language card's 16K, or its part of the auxiliary RAM for Y = 1
        sta RESULT
        lda $C083
        lda $C083
        cpy #0
        beq .main
        sta $C009
.main:  lda #$55
        sta $D000
        eor $D000
        bne .none
        lda #$AA
        sta $D000
        eor $D000
        bne .none
        sta RESULT
        tay
        sty PTR
        ldx #$D0
        stx PTR+1
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        bne .fill
        lda $C08B               ; the other 4K at $D000
        lda $C08B
        stx PTR+1
.fill2: tya
        eor PTR+1
        eor #$FF
        sta (PTR),y
        iny
        bne .fill2
        inc PTR+1
        lda PTR+1
        cmp #$E0
        bne .fill2
        stx PTR+1
.check2:
        tya
        eor PTR+1
        eor #$FF
        cmp (PTR),y
        beq .good2
        lda #1
        sta RESULT
.good2: iny
        bne .check2
        inc PTR+1
        lda PTR+1
        cmp #$E0
        bne .check2
        lda $C083
        lda $C083
        stx PTR+1
.check: tya
        eor PTR+1
        cmp (PTR),y
        beq .good
        lda #1
        sta RESULT
.good:  iny
        bne .check
        inc PTR+1
        bne .check
.none:  lda $C082
        sta $C008
        rts
stubs_end:

; The IIc Plus's MIG: its 2K, 32 bytes at a time, and the drive it puts on the second line. A comes back with 0 for good
; memory, 1 for bad and $FF where there is no MIG. RESULT gets the drive's register 15 (an 800K drive: bit 7 set) with
; its register 7 (a drive: bit 7 clear) in bit 6, and RESULT+1 the same with the drive outside.
plus:   sta $C028
        sta $CEA0
        lda #$5C
        sta $CE00
        eor $CE00
        bne plus_none
        tay                     ; Y: 0 for good
        ldx #64
.fill:  tya
        pha
        ldy #31
.byte:  jsr PLUS+value-plus
        sta $CE00,y
        dey
        bne .byte
        jsr PLUS+value-plus
        sta $CE20               ; the last, and on to the next
        pla
        tay
        dex
        bne .fill
        sta $CEA0
        ldx #64
        stx SAVE                ; (nothing yet)
.check: ldy #31
.cell:  jsr PLUS+value-plus
        eor $CE00,y
        beq .good
        lda #0
        sta SAVE
.good:  dey
        bne .cell
        jsr PLUS+value-plus
        eor $CE20
        beq .good2
        lda #0
        sta SAVE
.good2: dex
        bne .check
        sta $CE60               ; not the 3.5-inch drives outside
        sta $CC80
        jsr PLUS+sense-plus
        sta RESULT
        sta $CCC0
        jsr PLUS+sense-plus
        sta RESULT+1
        bit $CE40
        lda SAVE
        eor #64
        beq plus_out
        lda #1
        bne plus_out
plus_none:
        lda #$FF
plus_out:
        sta $C028
        rts
value:  tya                     ; for page X and place Y
        asl a
        asl a
        asl a
        sta KEYAT
        txa
        eor KEYAT
        rts
sense:  bit $C0EB
        bit $C0E9
        bit $C0E1               ; the register's number: 7
        bit $C0E3
        bit $C0E5
        bit $CE40
        bit $C0ED
        lda $C0EE
        and #$80
        lsr a
        sta KEYAT
        bit $CE60               ; and 15
        lda $C0EE
        and #$80
        ora KEYAT
        bit $C0E8
        bit $C0EC
        bit $C0E0
        bit $C0E2
        bit $C0E4
        bit $C0EA
        rts
plus_end:

clear:  ldx #0
        lda #$A0
.clear: sta $0400,x
        sta $0500,x
        sta $0600,x
        sta $0700,x
        inx
        bne .clear
        rts

; X frames
wait:   jsr frame
        dex
        bne wait
        rts
frame:  lda KIND
        beq .delay
        cmp #2
        beq .latched
.on:    bit $C019
        bpl .on
.off:   bit $C019
        bmi .off
        rts
.latched:
        sta $C070
.wait:  bit $C019
        bpl .wait
        rts
.delay: txa
        pha
        ldx #13
        ldy #0
.count: dey
        bne .count
        dex
        bne .count
        pla
        tax
        rts

; X half waves of 5A cycles
tone:   sta SAVE
.half:  bit $C030
        ldy SAVE
.delay: dey
        bne .delay
        dex
        bne .half
        rts

; the text at YA at the start of the row X
line:   pha
        jsr row
        pla
print:  sta TEXT
        sty TEXT+1
        ldy #0
.next:  lda (TEXT),y
        beq .done
        jsr putc
        iny
        bne .next
.done:  rts
row:    txa
        lsr a
        and #3
        ora #4
        sta CURSOR+1
        txa
        and #$18
        sta CURSOR              ; eight times the third of the screen: 40 is five times that
        asl a
        asl a
        ora CURSOR
        sta CURSOR
        txa
        lsr a
        bcc .even
        lda CURSOR
        ora #$80
        sta CURSOR
.even:  rts
putc:   sty SAVE
        ldy #0
        ora #$80
        sta (CURSOR),y
        ldy SAVE
        inc CURSOR
        rts
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr digit
        pla
        and #$0F
digit:  cmp #10
        bcc .number
        adc #6
.number:
        adc #'0'
        jmp putc
verdict:
        cmp #0
        bne .fault
        lda #lo(t_good)
        ldy #hi(t_good)
        jmp print
.fault: lda #lo(t_fault)
        ldy #hi(t_fault)
        jmp print
none:   lda #lo(t_none)
        ldy #hi(t_none)
        jmp print

; ---- a Mockingboard in slot 4 ----
mocking:
        ldx #11
        lda #lo(t_mocking)
        ldy #hi(t_mocking)
        jsr line
        lda $C404               ; its first timer's low byte, four cycles apart
        ldx $C404
        stx SAVE
        ldx $C484               ; and the second's
        ldy $C484
        sec
        sbc SAVE
        cmp #4
        bne .none
        sty SAVE
        txa
        sec
        sbc SAVE
        cmp #4
        beq .there
.none:  jsr none
        jmp printer
.there: lda #0
        sta FAULT
        ldy #0                  ; each half: its page's $00, then $80
.half:  lda #$FF
        sta $C403,y
        lda #7
        sta $C402,y
        lda #0
        sta $C400,y             ; /RESET
        lda #4
        sta $C400,y
        ldx #14                 ; the sound chip's registers, written and read back
.put:   dex
        bmi .read
        txa
        jsr psg_latch
        lda psg_values,x
        sta $C401,y
        lda #6
        jsr psg_strobe
        jmp .put
.read:  ldx #14
.get:   dex
        bmi .timer
        txa
        jsr psg_latch
        lda #0
        sta $C403,y
        lda #5
        sta $C400,y
        lda $C401,y
        cmp psg_reads,x
        beq .right
        inc FAULT
.right: lda #4
        sta $C400,y
        lda #$FF
        sta $C403,y
        jmp .get
.timer: lda #0                  ; one interrupt from its first timer
        sta TICKS
        sta $C40B,y
        lda #$C0
        sta $C40E,y
        sta $C404,y
        lda #$10
        sta $C405,y
        cli
        lda #60                 ; the tone, for five frames
        jsr psg_wait
        sei
        lda TICKS
        cmp #1
        beq .once
        inc FAULT
.once:  lda #$7F
        sta $C40E,y
        lda #0                  ; quiet
        sta $C400,y
        cpy #$80
        beq .done
        ldy #$80
        jmp .half
.done:  lda FAULT
        jsr verdict

; ---- the parallel card in slot 1, whose program is printer.bin ----
printer:
        jsr parallel
        jsr clock_card
        lda $C300               ; and the 80-column card in slot 3, whose program is columns.bin
        cmp #'V'
        bne .none
        ldx #13
        lda #lo(t_columns)
        ldy #hi(t_columns)
        jsr line
        jsr $C302
        jmp verdict
.none:  rts
clock_card:
        lda $C500               ; ProDOS knows a clock by these four bytes
        cmp #$08
        bne .none
        lda $C502
        cmp #$28
        bne .none
        lda $C504
        cmp #$58
        bne .none
        lda $C506
        cmp #$70
        bne .none
        ldx #10
        lda #lo(t_dates)
        ldy #hi(t_dates)
        jsr line
        lda #$A3                ; the form with all of it
        jsr $C50B
        jsr $C508
        ldx #14                 ; the minute is still the first
.time:  lda $0200,x
        and #$7F
        cmp t_time,x
        bne .bad
        dex
        bpl .time
        lda #0
        jmp verdict
.bad:   lda #1
        jmp verdict
.none:  rts
parallel:
        ldx #12
        lda #lo(t_printer)
        ldy #hi(t_printer)
        jsr line
        lda $C100               ; its pages change places, and a read lets it strobe (each byte is its place, EOR $5A)
        cmp #$1A
        beq .there
        jmp none
.there: lda $C140
        cmp #$5A
        bne .bad
        lda $C093               ; ready, with paper
        cmp #$DF
        bne .bad
        lda #$56                ; V
        sta $C090
        ldx $C094               ; busy
        bmi .bad
        lda $C1C0               ; and its program waits
        cmp #$9A
        bne .bad
        ldx #30
.wait:  dex
        bne .wait
        ldx $C094
        bpl .bad
        lda $C1C0
        cmp #$DA
        bne .bad
        lda #0
        jmp verdict
.bad:   lda #1
        jmp verdict

psg_latch:
        sta $C401,y
        lda #7
psg_strobe:
        sta $C400,y
        lda #4
        sta $C400,y
        rts
psg_wait:
        sta COUNT
.outer: ldx #0
.inner: dex
        bne .inner
        dec COUNT
        bne .outer
        rts

; a tone, noise and an envelope, all channels different; and what the chip gives back of them
psg_values:
        db $80,$F1,$55,$02,$AA,$03,$FF,$F0,$FF,$0C,$0A,$34,$12,$FE
psg_reads:
        db $80,$01,$55,$02,$AA,$03,$1F,$F0,$1F,$0C,$0A,$34,$12,$0E

irq:    inc TICKS
        sta $C070
        bit $C404               ; a Mockingboard's timers let go
        bit $C484
nmi:    rti

t_title:
        db "VITRINE TEST ROM - APPLE II",0
t_ii:   db "II OR II PLUS ",0
t_iie:  db "IIE ",0
t_iic:  db "IIC ",0
t_laser:
        db "LASER 128 ",0
k_low:  db lo(t_ii),lo(t_iie),lo(t_iic),lo(t_laser)
k_high: db hi(t_ii),hi(t_iie),hi(t_iic),hi(t_laser)
t_6502: db "6502",0
t_65c02:
        db "65C02",0
t_ram:  db "RAM 0000 TO ",0
t_zeros:
        db "00",0
t_card: db "LANGUAGE CARD",0
t_aux:  db "AUXILIARY RAM",0
t_1k:   db " 1K",0
t_64k:  db " 64K",0
t_switches:
        db "SWITCHES",0
t_basic:
        db "ROM AT D000",0
t_loops:
        db "LOOPS A FRAME ",0
t_paddles:
        db "PADDLES ",0
t_slots:
        db "SLOTS ",0
t_bank: db "SECOND BANK",0
t_irq:  db "INTERRUPTS",0
t_mocking:
        db "MOCKINGBOARD",0
t_printer:
        db "PRINTER CARD",0
t_dates:
        db "CLOCK CARD",0
t_time: db "06,01,15,10,00,"
t_columns:
        db "80 COLUMN CARD",0
t_serial:
        db "SERIAL",0
t_expansion:
        db " EXPANSION ",0
t_clock:
        db "CLOCK ",0
t_drive:
        db " DRIVE BANK",0
t_clone:
        db "PARTS ",0
t_disks:
        db "MIG 2K, DRIVES ",0
t_fast: db ", FAST",0
t_buttons:
        db "BUTTONS ",0
t_keys: db "KEYS",0
t_good: db " GOOD",0
t_fault:
        db " FAULT",0
t_none: db " NONE",0

        org $FFFA
        dw nmi
        dw start
        dw irq

; ---- the second 16K ----
; The Laser 128's slots, a letter for each part of it: the pages of slots 1 to 7, slot 1's for a serial printer, what each has at
; $C800, and the eight banks of the EX/2's slot 7. The first hardware's slot 6 has bank 2's place for its own.
        org $10100
        db "A",MARK
        org $10200
        db "B",MARK
        org $10300
        db "C",MARK
        org $10400
        db "D",MARK
        org $10500
        db "E",MARK
        org $10600
        db "F",MARK
        org $10700
        db "G",MARK
        org $10800
        db "A",MARK
        org $11000
        db "E",MARK
        org $11100
        db "S",MARK
        org $11800
        db "B",MARK
        org $12000
        db "0",MARK
        org $12400
        db "1",MARK
        org $12800
        db "F",MARK
        org $12C00
        db "3",MARK
        org $13000
        db "4",MARK
        org $13400
        db "5",MARK
        org $13800
        db "F",MARK
        org $13C00
        db "7",MARK
