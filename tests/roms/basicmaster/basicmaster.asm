; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Hitachi Basic Master Jr: 4K in the place of the monitor, with others.asm for the two
; other ROMs and font.asm for the characters. First come pictures of dots, from the first page and from the last, then
; the last with its dots turned round; then the words, on what the memory test found and the rest:
;   row 0       the title
;   row 1       the first 16K of RAM, tested before there is a stack, and the RAM from &4000 to &AFFF
;   rows 2-3    the RAM under BASIC, under the printer's ROM and the gap behind it, and under this ROM
;   rows 4-5    words from the other two ROMs
;   row 6       loops counted between two of the timer's interrupts, 60 a second
;   row 7       the trace interrupt: how many one-byte instructions ran after it was asked for
;   row 8       the sound converter: three tones, and its 32 levels
;   row 9       the keyboard's 13 lines, bits 0 to 3, and the modifiers, 1 = pressed, each key kept once seen
;   row 10      presses of BREAK
;   rows 12-13  every colour on every paper, by the colour adapter
;   rows 14-21  all 256 characters
        cpu 6800
RAMSTART equ $0000
RAMEND  equ $4000
SCREEN  equ $0100
DOTS    equ $0900
LASTDOTS equ $2700
MORE    equ $4000
BASIC   equ $B000
PRINTER equ $E000
LATCH   equ $E890
BORDER  equ $E891
COLOURON equ $E892
REVERSE equ $EE40
SOUND   equ $EE80
KEYS    equ $EEC0
TIMER   equ $EF00
TRACE   equ $EF40
BREAK   equ $EF80
BANKS   equ $EFD0
MODE    equ $EFE0

TICKS   equ $90
BREAKS  equ $91
STOPPED equ $92                 ; the low half of where the trace interrupt came
CELL    equ $93
SEEN    equ $A0                 ; 13 lines, and the modifiers
STACK   equ $07FF
AWAY    equ $0500               ; a copy of the memory test, for when this ROM is switched off

        org $F000
start:  sei
        include "../common/ram6800.asm"
        lds #STACK
        pshb
        clr REVERSE
        ldaa #1
        staa BORDER
        staa COLOURON

; ---- dots ----
        ldaa #$46               ; yellow on green
        staa LATCH
        ldx #SCREEN
.colour: staa 0,x               ; each cell's colour, for the dots too
        inx
        cpx #SCREEN+$300
        bne .colour
        ldx #DOTS
        ldaa #$81
.dots:  staa 0,x
        adda #$1D
        adca #0
        inx
        cpx #RAMEND
        bne .dots
        ldaa #$80
        jsr show
        ldaa #$8F
        jsr show
        ldaa #$80
        staa REVERSE
        ldaa #$8F
        jsr show
        clr REVERSE
        clr MODE

        ldaa #$07
        staa LATCH
        ldx #SCREEN
        ldaa #' '
.clear: staa 0,x
        inx
        cpx #SCREEN+$300
        bne .clear
        clra
        ldx #t_title
        jsr line

; ---- memory ----
        ldaa #1
        ldx #t_ram
        jsr line
        pulb
        jsr verdict
        ldx #t_more
        jsr print
        ldaa #$5A               ; an open bus doesn't keep both
        staa MORE
        ldab #$A5
        stab MORE+1
        cmpa MORE
        bne .small
        cmpb MORE+1
        beq .large
.small: ldx #t_none
        jsr print
        jmp .roms
.large: ldx #BASIC
        stx LIMIT
        ldx #MORE
        jsr ramtest
        jsr verdict
        ldaa #2
        ldx #t_basic
        jsr line
        ldaa #1
        staa BANKS
        ldx #PRINTER
        stx LIMIT
        ldx #BASIC
        jsr ramtest
        clr BANKS
        jsr verdict
        ldx #t_printer
        jsr print
        ldaa #2
        staa BANKS
        ldx #$E880
        stx LIMIT
        ldx #PRINTER
        jsr ramtest
        stab CELL
        ldx #$EE00
        stx LIMIT
        ldx #$E900              ; not the colour adapter's registers, which lie in between
        jsr ramtest
        clr BANKS
        orab CELL
        jsr verdict
        ldaa #3
        ldx #t_monitor
        jsr line
        ldx #rest               ; that part of this ROM goes to RAM
        stx SOURCE
        ldx #AWAY
        stx WHERE
.copy:  ldx SOURCE
        ldaa 0,x
        inx
        stx SOURCE
        ldx WHERE
        staa 0,x
        inx
        stx WHERE
        cpx #AWAY+restend-rest
        bne .copy
        ldx #0
        stx LIMIT
        ldx #start
        jsr AWAY
        jsr verdict
        ldx #AWAY+restend-rest  ; clears the copy, which has our words in it
        stx LIMIT
        ldx #AWAY
        jsr ramtest
.roms:  ldaa #4
        ldx #BASIC
        jsr line
        ldx #BASIC+$2FF0
        jsr print
        ldaa #5
        ldx #PRINTER
        jsr line
        ldx #PRINTER+$7F0
        jsr print

; ---- the timer ----
        ldaa #6
        ldx #t_loops
        jsr line
        cli
        ldaa TICKS
.tick:  cmpa TICKS
        beq .tick
        ldaa TICKS
        ldx #0
.loops: inx
        cmpa TICKS
        beq .loops
        sei
        jsr hexword

; ---- the trace interrupt ----
        ldaa #7
        ldx #t_trace
        jsr line
        ldaa BREAK
        ldaa TRACE
.traced: nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        ldaa STOPPED
        suba #lo(.traced)
        jsr hex

; ---- sound ----
        ldaa #8
        ldx #t_sound
        jsr line
        ldaa #200
        ldx #100
        jsr tone
        ldaa #100
        ldx #200
        jsr tone
        ldaa #50
        ldx #400
        jsr tone
        clra                    ; every level, up and down again
        ldab #63
.level: staa SOUND
        ldx #300
.hold:  dex
        bne .hold
        adda #2
        decb
        bne .level
        clr SOUND

; ---- colours and characters ----
        ldx #SCREEN+12*32
        clra
.pair:  tab
        aslb                    ; the paper in bits 4 to 6, the letter's colour in 0 to 2
        andb #$70
        staa CELL
        anda #7
        aba
        staa LATCH
        ldaa #'A'
        staa 0,x
        ldaa CELL
        inx
        inca
        cmpa #64
        bne .pair
        ldaa #$07
        staa LATCH
        clra
.all:   staa 0,x
        inx
        inca
        bne .all
        ldaa #23
        ldx #t_done
        jsr line
        cli

; ---- the keyboard, for ever ----
keys:   ldaa #9
        ldx #t_keys
        jsr line
        ldx #SEEN
        clr CELL
.line:  ldaa CELL
        oraa #$80               ; BREAK interrupts
        staa KEYS
        ldaa KEYS
        coma
        tab
        orab SEEN+13
        andb #$F0
        stab SEEN+13
        anda #$0F
        oraa 0,x
        staa 0,x
        jsr hex.digit
        inx
        inc CELL
        ldaa CELL
        cmpa #13
        bne .line
        ldaa SEEN+13
        jsr hex
        ldaa #10
        ldx #t_breaks
        jsr line
        ldaa BREAKS
        jsr hex
        bra keys

; ---- the parts used above ----
; the page of dots A for 24 ticks
show:   staa MODE
        cli
        ldaa TICKS
        adda #24
.wait:  cmpa TICKS
        bne .wait
        sei
        rts

; X half periods of about A * 6 cycles
tone:   staa CELL
        ldab #$3E
.half:  stab SOUND
        eorb #$3E
        ldaa CELL
.wait:  deca
        bne .wait
        dex
        bne .half
        rts

irq:    inc TICKS
        ldaa TIMER              ; reading takes the request away
        rti

nmi:    ldaa BREAK
        bpl .trace
        inc BREAKS
        rti
.trace: tsx
        ldaa 6,x
        staa STOPPED
        rti

; copied to RAM: tests the RAM under this ROM
rest:   ldaa #4
        staa BANKS
        bsr ramtest
        clr BANKS
        rts
        include "../common/text6800.asm"
restend:
t_title: db "VITRINE TEST ROM - BASIC MASTER",0
t_ram:  db "RAM ",0
t_more: db "  MORE ",0
t_none: db "NONE",0
t_basic: db "UNDER BASIC ",0
t_printer: db "  PRINTER ",0
t_monitor: db "UNDER THIS ROM ",0
t_loops: db "LOOPS A TICK ",0
t_trace: db "TRACED AFTER ",0
t_sound: db "SOUND: THREE TONES, 32 LEVELS",0
t_keys: db "KEYS ",0
t_breaks: db "BREAKS ",0
t_done: db "DONE",0

stop:   rti
        org $FFF8
        dwbe irq,stop,nmi,start
