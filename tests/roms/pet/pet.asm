; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the PETs and CBMs: 4K in the place of the KERNAL. pieces.asm is what it finds where the editor's
; and BASIC's ROMs would be, letters.asm the characters. It writes:
;   which ROMs there are, how much RAM there is and whether it is good, how much the screen has;
;   the 64K of an 8096 or 8296, in each of its four places, and a SuperPET's behind its window, with what the 6809 found;
;   the loops counted in 10 ms of the 6522's timer: the processor's speed; and a frame's length by its second timer;
;   whether the IEEE-488 bus gives back what the computer puts on it;
;   the characters, both sets in turn, and the keyboard's ten rows, each with every key that was down.
; Three tones, then silence.
; It writes on the screen, and in RAM from $0400 on as plain text.
        cpu 6502
PTR     equ $00                 ; variables, once page 0 is tested
TEXT    equ $02
CURSOR  equ $04
LOG     equ $06
FAULT   equ $08
END     equ $09                 ; the page after the RAM
LINE    equ $0A                 ; where the line begins
WIDTH   equ $0C
COUNT   equ $0D
PAGE    equ $0F
CONTROL equ $10
TICKS   equ $11
STAGE   equ $12
LAST    equ $13
SEED    equ $14
SEEN    equ $18                 ; ten bytes: the keyboard's rows
STUB    equ $0200               ; what must run from RAM
NOTES   equ $0400

SCREEN  equ $8000
PIA1    equ $E810
PIA2    equ $E820
VIA     equ $E840
CRTC    equ $E880
MAP     equ $FFF0
EDITOR  equ $E000

        org $F000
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
.bad:   ldy #$80
.good:  inx
        bne .zero
        sty FAULT
        lda #0                  ; how far the RAM goes: 1K at a time
        sta PTR
        ldy #0
        ldx #$04
.size:  stx PTR+1
        lda #$55
        sta (PTR),y
        cmp (PTR),y
        bne .sized
        lda #$AA
        sta (PTR),y
        cmp (PTR),y
        bne .sized
        inx
        inx
        inx
        inx
        cpx #$80
        bne .size
.sized: stx END
        ldx #1                  ; every page a pattern of its own, then the same the other way
.fill:  stx PTR+1
.fbyte: tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fbyte
        inx
        cpx END
        bne .fill
        ldx #1
.look:  stx PTR+1
.lbyte: tya
        eor PTR+1
        cmp (PTR),y
        beq .right
        sty FAULT
        inc FAULT
.right: eor #$FF
        sta (PTR),y
        cmp (PTR),y
        beq .right2
        inc FAULT
.right2: lda #0
        sta (PTR),y
        iny
        bne .lbyte
        inx
        cpx END
        bne .look
        ldx #$FF
        txs

        lda EDITOR              ; the screen
        sta WIDTH
        lda EDITOR+1
        beq .plain
        ldx #13
.crtc:  stx CRTC
        lda EDITOR+2,x
        sta CRTC+1
        dex
        bpl .crtc
.plain: lda #$0C                ; the first set of characters
        sta VIA+12
        ldx #0                  ; ports: the rows out, the columns in, the frame's beginning
        stx PIA1+1
        stx PIA1+3
        stx PIA1+2
        lda #$0F
        sta PIA1
        lda #$3C
        sta PIA1+1
        lda #$3D
        sta PIA1+3
        lda #0
        sta PIA2+1
        sta PIA2+3
        sta PIA2
        lda #$FF
        sta PIA2+2
        lda #$3C
        sta PIA2+1
        sta PIA2+3
        lda #$FF
        sta PIA2+2
        lda #$1E                ; ATN and NRFD out and high
        sta VIA+2
        sta VIA
        ldx #0                  ; the screen's own RAM: 1K comes round again, 2K, or the 8296's 8K
        lda #1
        sta SCREEN
        lda #2
        sta SCREEN+$0400
        lda SCREEN
        cmp #1
        bne .shown
        inx
        lda #3
        sta SCREEN+$0800
        cmp SCREEN+$0800
        bne .shown
        inx
.shown: stx STAGE
        ldx #$80
        stx PTR+1
        ldy #0
.clear: lda #$20
        sta (PTR),y
        iny
        bne .clear
        inc PTR+1
        lda PTR+1
        cmp #$88
        bne .clear
        lda #lo(SCREEN)
        sta CURSOR
        sta LINE
        lda #hi(SCREEN)
        sta CURSOR+1
        sta LINE+1
        lda #lo(NOTES)
        sta LOG
        lda #hi(NOTES)
        sta LOG+1

        lda #lo(t_title)
        ldy #hi(t_title)
        jsr write
        lda #lo(EDITOR+16)
        ldy #hi(EDITOR+16)
        jsr write
        lda #lo(t_basic)
        ldy #hi(t_basic)
        jsr write
        ldy #hi($B000)
        lda $B000               ; BASIC 4 begins 4K before the others
        cmp #'4'
        beq .four
        ldy #hi($C000)
.four:  lda #0
        jsr write
        lda #lo(t_ram)
        ldy #hi(t_ram)
        jsr write
        lda END
        lsr a
        lsr a
        jsr number
        lda #'K'
        jsr put
        lda FAULT
        jsr verdict
        lda #lo(t_screen)
        ldy #hi(t_screen)
        jsr write
        ldx STAGE
        lda screens,x
        jsr put
        lda #'K'
        jsr put
        jsr expansion
        jsr super
        jsr timers
        jsr bus

        lda #lo(t_chars)
        ldy #hi(t_chars)
        jsr write
        jsr newline
        ldx #0                  ; all 256, straight onto the screen
        ldy #0
.all:   txa
        sta (CURSOR),y
        inc CURSOR
        bne .same
        inc CURSOR+1
.same:  inx
        bne .all
        lda #lo(SCREEN+20*40)
        ldx #hi(SCREEN+20*40)
        ldy WIDTH
        cpy #40
        beq .narrow
        lda #lo(SCREEN+20*80)
        ldx #hi(SCREEN+20*80)
.narrow: sta LINE
        sta CURSOR
        stx LINE+1
        stx CURSOR+1
        lda #lo(t_keys)
        ldy #hi(t_keys)
        jsr write

        ldx #9
        lda #0
.none:  sta SEEN,x
        dex
        bpl .none
        sta TICKS
        sta STAGE
        lda #$10                ; the shift register goes round for ever at the second timer's speed: the sound
        sta VIA+11
        lda #$0F
        sta VIA+10
        lda PIA1+2
        cli
forever:
        lda TICKS
.wait:  cmp TICKS
        beq .wait
        ldx #0
.row:   stx PIA1
        nop
        lda PIA1+2
        eor #$FF
        ora SEEN,x
        sta SEEN,x
        inx
        cpx #10
        bne .row
        lda LINE                ; the rows again in the same places
        clc
        adc #5
        sta CURSOR
        lda LINE+1
        adc #0
        sta CURSOR+1
        lda LOG
        pha
        lda LOG+1
        pha
        ldx #0
.show:  lda SEEN,x
        jsr hex
        lda #' '
        jsr put
        inx
        cpx #10
        bne .show
        pla
        sta LOG+1
        pla
        sta LOG
        lda TICKS               ; every 32 frames a tone, every 64 the other characters
        lsr a
        lsr a
        lsr a
        lsr a
        lsr a
        cmp STAGE
        beq forever
        sta STAGE
        tax
        cpx #4
        bcs .quiet
        lda tones,x
        sta VIA+8
        jmp .set
.quiet: lda #0                  ; the shift register stops
        sta VIA+11
.set:   txa
        and #2
        ora #$0C
        sta VIA+12
        jmp forever

irq:    pha
        lda PIA1+2
        inc TICKS
        pla
nmi:    rti

; ---- the 64K of an 8096: $FFF0's bits 2 and 3 choose its quarters, two at $8000 and two at $C000, where this ROM is
expansion:
        lda #lo(t_expansion)
        ldy #hi(t_expansion)
        jsr write
        ldx #stub_end-stub
.copy:  lda stub-1,x
        sta STUB-1,x
        dex
        bne .copy
        lda #$80
        sta CONTROL
        jsr STUB                ; one page is enough to see whether there is any
        lda STUB+present-stub
        bne .there
        lda #lo(t_none)
        ldy #hi(t_none)
        jmp write
.there: lda #0
        sta FAULT
        ldx #0                  ; fill all four, then look at all four
.fill:  jsr place
        lda #0
        sta STUB+checking-stub
        jsr STUB+whole-stub
        inx
        cpx #4
        bne .fill
        ldx #0
.look:  jsr place
        lda #1
        sta STUB+checking-stub
        jsr STUB+whole-stub
        inx
        cpx #4
        bne .look
        lda FAULT
        jmp verdict
place:  stx SEED
        lda controls,x
        sta CONTROL
        lda pages,x
        sta PAGE
        clc
        adc #$40
        cmp #$00
        bne .end
        lda #$FF                ; the last page has the latch itself
.end:   sta LAST
        rts
controls: db $80,$84,$80,$88
pages:  db $80,$80,$C0,$C0

stub:   lda CONTROL             ; copied to STUB: whether what is written at $C000 stays
        sta MAP
        ldx #0
        lda $C000
        eor #$FF
        sta $C000
        cmp $C000
        bne .no
        inx
.no:    lda #0
        sta MAP
        stx STUB+present-stub
        rts
present: db 0
checking: db 0
whole:  lda CONTROL             ; a quarter, filled or looked at
        sta MAP
        lda #0
        sta PTR
        ldy #0
        lda PAGE
        sta PTR+1
.byte:  tya
        eor PTR+1
        eor SEED
        ldx #0
        cpx STUB+checking-stub
        bne .check
        sta (PTR),y
.on:    iny
        bne .byte
        inc PTR+1
        lda PTR+1
        cmp LAST
        bne .byte
        lda #0
        sta MAP
        ldx SEED
        rts
.check: cmp (PTR),y
        beq .on
        inc FAULT
        jmp STUB+.on-stub
stub_end:

; ---- a SuperPET: the 6809 was here first and left a line in the window's first bank
super:  lda $EFE0               ; the 6702 answers with one number after a reset
        cmp #$D6
        beq .yes
        rts
.yes:   jsr newline
        lda #$80
        sta $EFFC
        lda #0
        ldy #$90
        jsr write
        lda #lo(t_window)
        ldy #hi(t_window)
        jsr write
        lda #0
        sta FAULT
        sta PTR
        ldx #0
.fill:  jsr .bank
.fbyte: tya
        eor PTR+1
        eor SEED
        sta (PTR),y
        iny
        bne .fbyte
        inc PTR+1
        lda PTR+1
        cmp #$A0
        bne .fbyte
        inx
        cpx #16
        bne .fill
        ldx #0
.look:  jsr .bank
.lbyte: tya
        eor PTR+1
        eor SEED
        cmp (PTR),y
        beq .good
        inc FAULT
.good:  iny
        bne .lbyte
        inc PTR+1
        lda PTR+1
        cmp #$A0
        bne .lbyte
        inx
        cpx #16
        bne .look
        lda FAULT
        jsr verdict
        lda #lo(t_serial)
        ldy #hi(t_serial)
        jsr write
        lda $EFF1
        jmp hex
.bank:  txa
        ora #$80
        sta $EFFC
        stx SEED
        lda #$90
        sta PTR+1
        ldy #0
        rts

; ---- the 6522's timers: loops in 10,000 cycles, then the cycles from one frame to the next
timers: lda #lo(t_speed)
        ldy #hi(t_speed)
        jsr write
        lda #0
        sta VIA+11
        sta COUNT
        sta COUNT+1
        lda #lo(9998)
        sta VIA+4
        lda #hi(9998)
        sta VIA+5
.count: inc COUNT
        bne .low
        inc COUNT+1
.low:   bit VIA+13
        bvc .count
        lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex
        lda #lo(t_frame)
        ldy #hi(t_frame)
        jsr write
        lda PIA1+2
.edge:  bit PIA1+3
        bpl .edge
        lda #$FF
        sta VIA+8
        sta VIA+9
        lda PIA1+2
.next:  bit PIA1+3
        bpl .next
        ldx VIA+8
        ldy VIA+9
        tya
        eor #$FF
        jsr hex
        txa
        eor #$FF
        and #$F0                ; the loops' own time would show in the last digit
        jmp hex

; ---- the bus's receivers hear the computer's own drivers
bus:    lda #lo(t_bus)
        ldy #hi(t_bus)
        jsr write
        lda #0
        sta FAULT
        ldx #7
.each:  lda masks,x
        sta PIA2+2
        cmp PIA2
        beq .good
        inc FAULT
.good:  dex
        bpl .each
        lda #$FF
        sta PIA2+2
        lda FAULT
        jmp verdict
masks:  db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F

; ---- writing: text to 0, a number under 100, two hexadecimal digits, a character. X is kept.
verdict:
        beq .good
        lda #lo(t_fault)
        ldy #hi(t_fault)
        jmp write
.good:  lda #lo(t_good)
        ldy #hi(t_good)
write:  sta TEXT
        sty TEXT+1
        ldy #0
.next:  lda (TEXT),y
        beq .done
        cmp #13
        bne .char
        jsr newline
        jmp .on
.char:  jsr put
.on:    iny
        bne .next
.done:  rts
number: ldy #'0'-1
.tens:  iny
        sec
        sbc #10
        bcs .tens
        adc #10+'0'
        pha
        tya
        cmp #'0'
        beq .one
        jsr put
.one:   pla
        jmp put
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #15
.digit: cmp #10
        bcc .low
        adc #6
.low:   adc #'0'
put:    sty PTR
        ldy #0
        sta (LOG),y
        inc LOG
        bne .page
        inc LOG+1
.page:  cmp #$40
        bcc .sign
        and #$1F
.sign:  sta (CURSOR),y
        inc CURSOR
        bne .same
        inc CURSOR+1
.same:  ldy PTR
        rts
newline:
        lda #' '
        jsr put
        lda LINE
        clc
        adc WIDTH
        sta LINE
        sta CURSOR
        lda LINE+1
        adc #0
        sta LINE+1
        sta CURSOR+1
        rts

screens: db "128"
tones:  db 200,150,110,80
t_title: db "VITRINE TEST ROM - PET",13,"EDITOR ROM ",0
t_basic: db 13,"BASIC ROM ",0
t_ram:  db 13,"RAM ",0
t_screen: db 13,"SCREEN RAM ",0
t_expansion: db 13,"EXPANSION 64K",0
t_window: db 13,"WINDOW 64K",0
t_serial: db 13,"SERIAL CHIP ",0
t_speed: db 13,"LOOPS IN 10 MS ",0
t_frame: db 13,"FRAME ",0
t_bus:  db 13,"IEEE-488 BUS",0
t_chars: db 13,"CHARACTERS",0
t_keys: db "KEYS ",0
t_good: db " GOOD",0
t_fault: db " FAULT",0
t_none: db " NONE",0

        ds $FFFA-$,$FF
        dw nmi,start,irq
