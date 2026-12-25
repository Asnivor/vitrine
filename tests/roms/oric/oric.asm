; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Orics: 16K in the place of BASIC, or of the Telestrat's Telemon. It shows a picture
; in HIRES for half a second, then writes:
;   where the RAM ends and whether it is good, and the RAM under the ROM where a disk interface or the Telestrat can
;   switch to it;
;   which disk interface there is, and its chip's track register;
;   the loops counted between two of the 6522's timer interrupts, 10 ms apart: the processor's speed;
;   the sound chip's registers, written and read again; whether a printer answers;
;   the Telestrat's cartridges, its serial chip's status and its joysticks;
;   the colours, tall, flashing and inverse letters and the second character set;
;   and the keyboard's eight rows, each the last that had a key down.
; Three tones, the second with the picture at 60 Hz, then noise that dies away.
; eprom.asm takes the place of a disk interface's own ROM, and comes here with Y = 1.
        cpu 6502
PTR     equ $00                 ; variables, once page 0 is tested
TEXT    equ $02
CURSOR  equ $04
FAULT   equ $06
END     equ $07                 ; the page after the RAM
FIRST   equ $08
LAST    equ $09                 ; the page a test ends before
STAGE   equ $0A
FACE    equ $0B                 ; 0 no disk interface, 1 the Microdisc, 2 the Jasmin, 3 the Telestrat's
CTRL    equ $0C                 ; the register that switches the RAM in, by writing INSIDE, and the ROM, by OUTSIDE
INSIDE  equ $0E
OUTSIDE equ $0F
COUNT   equ $10
CHIP    equ $12                 ; the disk chip
SEEN    equ $14                 ; eight bytes: the keyboard's rows
COLUMN  equ $1C
ROWS    equ $1D
CAME    equ $1E                 ; how we came here
STUBS   equ $0500               ; what must run from RAM

VIA     equ $0300
VIA2    equ $0320
SCREEN  equ $BB80
BIG     equ $A000

        org $C000
        jmp start
        jmp entered             ; from a disk interface's ROM

start:  ldy #0
entered:
        sei
        cld
        lda #$00                ; the VIA's port A in, port B's keyboard bit in
        sta VIA+3
        lda #$7F
        sta VIA+14
        lda #$CC
        sta VIA+12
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
        sty CAME
        tya
        and #$80
        sta FAULT
        lda #$C0
        sta END
        lda #$55
        sta $0400
        lda #$AA
        sta $4400
        cmp $0400
        bne .whole
        lda #$40                ; 16K comes round again
        sta END
.whole: lda #0
        sta STAGE
        lda #1                  ; pages 1 and 2, so there is no stack yet
        ldx #3
        jmp ram
tested: ldx #$FF
        txs
        inc STAGE
        lda #4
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

        lda #lo(9998)           ; 10,000 cycles a turn
        sta VIA+4
        lda #$40
        sta VIA+11
        lda #hi(9998)
        sta VIA+5
        jsr letters
        jsr hires
        jsr letters             ; (the picture lay over them)
        jsr clear
        ldx #0
        lda #lo(t_title)
        ldy #hi(t_title)
        jsr line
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

; ---- what is on the expansion port ----
        lda #0
        sta FACE
        lda #$FF                ; the Telestrat's second 6522, or the first one again: its port keeps bank 7 in
        sta VIA2+1
        lda #0
        sta VIA+3
        lda #$5F
        sta VIA2+3
        lda VIA+3
        bne .not_telestrat
        lda VIA2+3
        cmp #$5F
        bne .not_telestrat
        lda #7
        sta VIA2+3
        ldx #3
        bne .found
.not_telestrat:
        lda #0
        sta VIA+3
        lda #1                  ; the Jasmin's latch reads back
        sta $3F8
        lda $3F8
        cmp #1
        bne .not_jasmin
        lda #0
        sta $3F8
        lda $3F8
        bne .not_jasmin
        lda #1
        sta $3F9
        ldx #2
        bne .found
.not_jasmin:
        ldx #0
        lda CAME
        and #1
        beq .found
        ldx #1
.found: stx FACE
        lda #$7F                ; the timers those writes may have set off
        sta VIA+13
        lda c_low,x
        sta CTRL
        lda c_high,x
        sta CTRL+1
        lda c_inside,x
        sta INSIDE
        lda c_outside,x
        sta OUTSIDE
        lda c_chip,x
        sta CHIP
        lda c_page,x
        sta CHIP+1

        ldx #3
        lda #lo(t_under)
        ldy #hi(t_under)
        jsr line
        lda FACE
        bne .under
        jsr none
        jmp disk
.under: lda #0
        sta FAULT
        jsr STUBS+under-stubs
        lda FAULT
        jsr verdict

disk:   ldx #4
        lda #lo(t_disk)
        ldy #hi(t_disk)
        jsr line
        ldx FACE
        lda n_low,x
        ldy n_high,x
        jsr print
        lda FACE
        beq speed
        lda #0
        sta FAULT
        lda #$A5
        jsr track
        lda #$3C
        jsr track
        lda FAULT
        jsr verdict

; ---- the speed ----
speed:  lda #lo(9998)           ; 10,000 cycles a turn
        sta VIA+4
        lda #$40
        sta VIA+11
        lda #hi(9998)
        sta VIA+5
        ldx #5
        lda #lo(t_loops)
        ldy #hi(t_loops)
        jsr line
        lda #0
        sta COUNT
        sta COUNT+1
        jsr tick
.count: inc COUNT
        bne .same
        inc COUNT+1
.same:  bit VIA+13
        bvc .count
        lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex

; ---- the sound chip ----
        lda #$F7
        sta VIA+2
        lda #$10                ; the printer's strobe high, the cassette's motor off
        sta VIA
        ldx #6
        lda #lo(t_sound)
        ldy #hi(t_sound)
        jsr line
        lda #0
        sta FAULT
        ldx #6
.write: lda pattern,x
        jsr ay
        dex
        bpl .write
        ldx #6
.read:  jsr ay_read
        cmp pattern,x
        beq .right
        lda #1
        sta FAULT
.right: dex
        bpl .read
        lda FAULT
        jsr verdict

; ---- the printer ----
        ldx #7
        lda #lo(t_printer)
        ldy #hi(t_printer)
        jsr line
        lda #$FF
        sta VIA+3
        lda #'V'
        sta VIA+1
        lda #$02
        sta VIA+13
        lda #0
        sta VIA
        lda #$10
        sta VIA
        ldx #20
.ack:   dex
        bne .ack
        lda VIA+13
        and #2
        beq .silent
        lda #lo(t_ready)
        ldy #hi(t_ready)
        jsr print
        jmp banks
.silent:
        jsr none

; ---- the Telestrat's own ----
banks:  lda FACE
        cmp #3
        bne show
        ldx #6
.bank:  stx COUNT
        txa
        clc
        adc #4
        tax
        lda #lo(t_bank)
        ldy #hi(t_bank)
        jsr line
        lda COUNT
        jsr digit
        lda #' '
        jsr putc
        lda #0
        sta PTR
        lda #$C0
        sta PTR+1
        ldx #0
.mark:  ldy PTR
        inc PTR
        stx LAST
        lda #0
        sta TEXT
        lda #$C0
        sta TEXT+1
        lda COUNT
        jsr STUBS+peek-stubs
        cmp #' '
        bcc .marked
        cmp #'_'+1
        bcs .marked
        jsr putc
        ldx LAST
        inx
        cpx #12
        bne .mark
.marked:
        ldx COUNT
        dex
        cpx #3
        bne .bank
        ldx #11
        lda #lo(t_serial)
        ldy #hi(t_serial)
        jsr line
        lda #0
        sta $31D
        lda $31D
        jsr hex
        lda #$C0                ; the joysticks: two bits choose one, five are the stick
        sta VIA2+2

; ---- what the ULA can do ----
show:   ldx #0
.show:  lda shown,x
        sta SCREEN+40*14,x
        inx
        cpx #240
        bne .show

; ---- three tones and a noise ----
        ldx #12
        lda #lo(t_tones)
        ldy #hi(t_tones)
        jsr line
        ldx #13
.quiet: lda tones,x
        jsr ay
        dex
        bpl .quiet
        ldx #12
        jsr wait
        lda #$18                ; text at 60 Hz
        sta SCREEN
        ldx #8
        lda #0
        jsr ay
        ldx #9
        lda #12
        jsr ay
        ldx #12
        jsr wait
        lda #$1A
        sta SCREEN
        ldx #9
        lda #0
        jsr ay
        ldx #10
        lda #12
        jsr ay
        ldx #12
        jsr wait
        ldx #7                  ; the noise on A, with the envelope
        lda #$77
        jsr ay
        ldx #10
        lda #0
        jsr ay
        ldx #8
        lda #16
        jsr ay
        ldx #13
        lda #0
        jsr ay
        ldx #30
        jsr wait
        ldx #8
        lda #0
        jsr ay

        ldx #7
        lda #0
.none:  sta SEEN,x
        dex
        bpl .none
        ldx #25
        lda #lo(t_keys)
        ldy #hi(t_keys)
        jsr line

; ---- the keyboard ----
keys:   ldx #7
        lda #$7F                ; port A of the sound chip out
        jsr ay
        ldx #26
        jsr row
        ldx #0
.row:   stx ROWS
        txa
        ora #$10
        sta VIA
        ldx #14
        lda #0                  ; any key of the row?
        jsr ay
        lda VIA
        and #8
        beq .shown
        lda #$FE
        sta COLUMN
        lda #0
        sta COUNT
.column:
        ldx #14
        lda COLUMN
        jsr ay
        nop
        lda VIA
        and #8
        cmp #8                  ; into the carry
        ror COUNT
        sec
        rol COLUMN
        bcs .column
        ldx ROWS
        lda COUNT
        sta SEEN,x
.shown: ldx ROWS
        lda SEEN,x
        jsr hex
        lda #' '
        jsr putc
        ldx ROWS
        inx
        cpx #8
        bne .row
        lda FACE
        cmp #3
        bne keys
        lda #$80                ; the left joystick, then the right
        jsr stick
        lda #$40
        jsr stick
        jmp keys
stick:  sta VIA2
        nop
        lda VIA2
        and #$1F
        jsr hex
        lda #' '
        jmp putc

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

; These two run from RAM, and work wherever they are.
stubs:
peek:   sta VIA2+1              ; byte Y of the bank A
        lda (TEXT),y
        pha
        lda #7
        sta VIA2+1
        pla
        rts
under:  ldy #0                  ; the 16K under the ROM
        lda INSIDE
        sta (CTRL),y
        sty PTR
        lda #$C0
        sta PTR+1
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        bne .fill
        lda #$C0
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
        bne .check
        lda OUTSIDE
        sta (CTRL),y
        rts
stubs_end:

; the character sets for text and for HIRES: ours, and in the second set blocks of the character's own bits
letters:
        lda #lo(font)
        sta PTR
        lda #hi(font)
        sta PTR+1
        ldy #0
.set:   lda (PTR),y             ; a cell is six dots wide
        lsr a
        sta $B500,y
        sta $9900,y
        iny
        bne .set
        inc PTR+1
.set2:  lda (PTR),y
        lsr a
        sta $B600,y
        sta $9A00,y
        iny
        bne .set2
        ldx #0
.block: txa
        sta $B900,x
        sta $BA00,x
        eor #$3F
        sta $BB00,x
        inx
        cpx #$80
        bne .block
.block2:
        txa
        lsr a
        sta $B900,x
        sta $BA00,x
        inx
        bne .block2
        rts

clear:  ldx #0
        lda #' '
.clear: sta SCREEN,x
        sta SCREEN+256,x
        sta SCREEN+512,x
        sta SCREEN+768,x
        sta SCREEN+28*40-256,x
        inx
        bne .clear
        lda #$1A
        sta BIG
        sta SCREEN
        rts

; A picture of 200 lines with a word under it. Without the RAM for it (16K comes round) it lies over the letters: none.
hires:  lda END
        cmp #$C0
        beq .big
        rts
.big:   jsr clear
        lda #$1E
        sta SCREEN
        ldx #4
        jsr wait
        lda #lo(BIG)
        sta PTR
        lda #hi(BIG)
        sta PTR+1
        ldx #0
.line:  ldy #0
        txa
        lsr a
        lsr a
        lsr a
        and #7
        ora #$10                ; a paper for every eight lines
        sta (PTR),y
        iny
        eor #$17                ; and its opposite for the ink
        sta (PTR),y
        iny
.byte:  stx COUNT
        tya
        eor COUNT
        ora #$40
        cpx #100
        bcc .plain
        ora #$80
.plain: sta (PTR),y
        iny
        cpy #40
        bne .byte
        lda PTR
        clc
        adc #40
        sta PTR
        bcc .same
        inc PTR+1
.same:  inx
        cpx #200
        bne .line
        ldx #25
        lda #lo(t_hires)
        ldy #hi(t_hires)
        jsr line
        ldx #50
        jsr wait
        lda #$1A
        sta BIG
        ldx #3
        jmp wait

; X ticks of 10 ms
wait:   jsr tick
        dex
        bne wait
        rts
tick:   lda VIA+4
.tick:  bit VIA+13
        bvc .tick
        lda VIA+4
        rts

; the disk chip's track register, with A
track:  ldy #1
        sta (CHIP),y
        sta COUNT
        ldx #30
.wait:  dex
        bne .wait
        lda (CHIP),y
        cmp COUNT
        beq .good
        lda #1
        sta FAULT
.good:  rts

; A to the sound chip's register X; X is kept
ay:     pha
        lda #$FF
        sta VIA+3
        stx VIA+15
        lda #$EE
        sta VIA+12
        lda #$CC
        sta VIA+12
        pla
        sta VIA+15
        lda #$EC
        sta VIA+12
        lda #$CC
        sta VIA+12
        rts
ay_read:
        lda #$FF
        sta VIA+3
        stx VIA+15
        lda #$EE
        sta VIA+12
        lda #$CC
        sta VIA+12
        lda #0
        sta VIA+3
        lda #$CE
        sta VIA+12
        nop
        lda VIA+15
        pha
        lda #$CC
        sta VIA+12
        pla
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
row:    lda #lo(SCREEN+2)
        sta CURSOR
        lda #hi(SCREEN+2)
        sta CURSOR+1
        cpx #0
.row:   beq .there
        lda CURSOR
        clc
        adc #40
        sta CURSOR
        bcc .same
        inc CURSOR+1
.same:  dex
        jmp .row
.there: rts

verdict:
        cmp #0
        bne .fault
        lda #lo(t_good)
        ldy #hi(t_good)
        bne print
.fault: lda #lo(t_fault)
        ldy #hi(t_fault)
        bne print
none:   lda #lo(t_none)
        ldy #hi(t_none)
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
; The character A at the cursor; X and Y are kept
putc:   sty PTR+1
        ldy #0
        sta (CURSOR),y
        ldy PTR+1
        inc CURSOR
        bne .same
        inc CURSOR+1
.same:  rts

; no interface, the Microdisc, the Jasmin, the Telestrat
c_low:  db 0,lo($0314),lo($03FA),lo(VIA2+1)
c_high: db 0,hi($0314),hi($03FA),hi(VIA2+1)
c_inside:
        db 0,$80,1,0
c_outside:
        db 0,$82,0,7
c_chip: db 0,lo($0310),lo($03F4),lo($0310)
c_page: db 0,3,3,3
n_low:  db lo(t_none),lo(t_microdisc),lo(t_jasmin),lo(t_telestrat)
n_high: db hi(t_none),hi(t_microdisc),hi(t_jasmin),hi(t_telestrat)

pattern: db $5A,$0C,$A5,$03,$3C,$09,$15
; three tones (A's 440 Hz, B's 660 Hz, C's 880 Hz), the noise's pitch, A alone on, the envelope 1.0 s long
tones:  db 142,0,95,0,71,0,12,$78,12,0,0,lo(3906),hi(3906),0

t_title: db "VITRINE TEST ROM - ORIC",0
t_ram:  db "RAM 0000 TO ",0
t_zeros: db "00 ",0
t_under: db "RAM UNDER THE ROM ",0
t_disk: db "DISK INTERFACE ",0
t_microdisc: db "MICRODISC ",0
t_jasmin: db "JASMIN ",0
t_telestrat: db "TELESTRAT ",0
t_loops: db "LOOPS IN 10 MS ",0
t_sound: db "SOUND CHIP ",0
t_printer: db "PRINTER ",0
t_ready: db "READY",0
t_bank: db "BANK ",0
t_serial: db "SERIAL ",0
t_tones: db "THREE TONES AND A NOISE",0
t_keys: db "KEYS",0
t_hires: db "HIRES",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
t_none: db "NONE ",0

; From row 14, 40 bytes each: the eight inks and the eight papers, flashing and inverse
; ones, the second character set, and tall letters (two rows alike, from an even one).
shown:  db 0,"BLACK",1,"RED",2,"GREEN",3,"YELLOW",4,"BLUE"
        ds shown+40-$,' '
        db 5,"MAGENTA",6,"CYAN",7,"WHITE"
        ds shown+80-$,' '
        db 16," ",17," ",18," ",19," ",20," ",21," ",22," ",23," ",0,16,7,"PAPERS"
        ds shown+120-$,' '
        db 12,"FLASHING",8," ",$C9,$CE,$D6,$C5,$D2,$D3,$C5," ",9,"SECOND SET 0129"
        ds shown+160-$,' '
        db 10,"TALL LETTERS",14," TALL AND FLASHING"
        ds shown+200-$,' '
        db 10,"TALL LETTERS",14," TALL AND FLASHING"
        ds shown+240-$,' '

        include "../common/font.asm"

nothing: rti

        org $FFFA
        dw nothing
        dw start
        dw nothing
