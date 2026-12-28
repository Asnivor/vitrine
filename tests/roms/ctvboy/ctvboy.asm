; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own cartridge for the TV Boy: the 4K inside its MC6801U4. The words are at $1000 in the 6847's codes and at $1200 in
; ASCII.

        cpu 6801
RAMSTART equ $1000
RAMEND  equ $1800
SCREEN  equ RAMSTART
COLUMNS equ 32
MODE    equ $2000
        include "../common/names6801.asm"
FRAMES  equ $90
THIS    equ $91
SEEN    equ $92
LINES   equ $93

        org $F000
start:  sei
        clra
        ldx #$0040              ; the processor's own 192 bytes, which a bit goes through
inside: ldab #1
.bit:   stab 0,x
        cmpb 0,x
        beq .good
        oraa #1
.good:  aslb
        bne .bit
        inx
        cpx #$0100
        bne inside
        lds #$00FF
        psha
        ldaa #$7F               ; the lines of controls, the sound, and HS to read
        staa DIR1
        ldaa #$03
        staa PORT1
        clr DIR2
        clr MODE
        ldx #RAMEND
        stx LIMIT
        clrb
        ldx #RAMSTART
        jsr ramtest
        pshb
        ldx #SCREEN
        ldaa #$60
.clear: staa 0,x
        inx
        cpx #SCREEN+512
        bne .clear

        clra
        ldx #t_title
        jsr line
        ldaa #2
        ldx #t_ram
        jsr line
        pulb
        jsr verdict
        ldaa #3
        ldx #t_inside
        jsr line
        pulb
        jsr verdict

        ldaa #4                 ; the frames in a quarter of a million cycles
        ldx #t_irq
        jsr line
        clr FRAMES
        cli
        ldx #41667
.wait:  dex                     ; 6 cycles
        bne .wait
        sei
        ldaa FRAMES
        jsr hex

        ldaa #5                 ; the lines of the picture in 65536 cycles, by HS
        ldx #t_lines
        jsr line
        ldx #0
        stx LINES
        ldd COUNTER
        std THIS+8
.high:  ldaa PORT1
        bpl .high
.low:   ldaa PORT1
        bmi .low
        ldx LINES
        inx
        stx LINES
        cpx #1000
        bne .high
        ldd COUNTER
        subd THIS+8
        jsr hexword

        ldaa #6
        ldx #t_sound
        jsr line
        ldaa #64
.tone:  ldx #60
.wave:  ldab #$63
        stab PORT1
        psha
.up:    deca
        bne .up
        ldab #$23
        stab PORT1
        pula
        psha
.down:  deca
        bne .down
        pula
        dex
        bne .wave
        lsra
        cmpa #16
        bcc .tone
        ldab #$43               ; and one that dies away
        stab PORT1
        ldx #t_done
        jsr print

        ldx #$1400              ; every mode, with a pattern below the words
.dots:  stx THIS
        ldaa THIS
        ldab THIS+1
        mul
        eorb #$5A
        stab 0,x
        inx
        cpx #RAMEND
        bne .dots
        ldx #modes
.mode:  ldaa 0,x
        inx
        staa MODE
        beq keys
        ldaa #6
        jsr hold
        bra .mode

; ---- the controls: each has its letter, which appears once it was held ----
keys:   ldaa #8
        ldx #t_keys
        jsr line
        clr SEEN
.again: ldaa #$02               ; the buttons' line low
        staa PORT1
        ldaa PORT2
        coma
        anda #$0E
        lsra
        psha
        ldaa #$01               ; the stick's
        staa PORT1
        ldaa PORT2
        coma
        anda #$1E
        asla
        asla
        pulb
        aba                     ; bits 0 to 2 the buttons, 3 to 6 the stick
        oraa SEEN
        staa SEEN
        ldx #SCREEN+8*COLUMNS+8
        stx CURSOR
        ldx #t_letters
        ldab #7
.show:  ldaa #'.'
        lsr SEEN
        bcc .none
        ldaa 0,x
        sec
        bra .put
.none:  clc
.put:   ror THIS
        jsr put
        inx
        decb
        bne .show
        lsr THIS
        ldaa THIS
        staa SEEN
        cmpa #$7F
        bne .again
        ldaa #9
        ldx #t_all
        jsr line
.end:   bra .end

put:    pshb
        pshx
        ldx CURSOR
        psha
        cmpa #$40
        bcc .store
        adda #$40
.store: staa 0,x
        pula
        inx
        stx CURSOR
        ldab #$FF               ; the copy, 512 bytes on
        abx
        abx
        staa 1,x
        pulx
        pulb
        rts

; A times 16384 cycles
hold:   psha
        ldaa COUNTER
        anda #$C0
        staa THIS
.wait:  ldaa COUNTER
        anda #$C0
        cmpa THIS
        beq .wait
        pula
        deca
        bne hold
        rts

irq:    inc FRAMES
none:   rti
        include "../common/text6801.asm"

modes:  db $20,$08,$28,$0C,$2C,$10,$30,$12,$32,$11,$31,$13,$33,0
t_title: db "VITRINE TESTS THE TV BOY",0
t_ram:  db "RAM ",0
t_inside: db "RAM IN THE PROCESSOR ",0
t_irq:  db "INTERRUPTS ",0
t_lines: db "1000 LINES IN ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_keys: db "SEEN    ",0
t_all:  db "ALL CONTROLS SEEN",0
t_letters: db "ABPUDLR"

        org $FFF0
        dwbe none,none,none,none,irq,none,none,start
