; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the National JR-200 and the Panasonic JR-200U: 8K in the place of the upper ROM, with
; basic.asm in the place of the lower one and characters.asm in the keyboard's processor. It draws what it finds:
;   row 0       the title
;   row 1       the 32K of RAM, tested before there is a stack
;   row 2       the memory of the picture and of the characters
;   row 3       the characters as the keyboard's processor sent them, and its switch for the cassette's speed
;   row 4       words from the lower ROM
;   row 5       loops counted between two pictures, by the colours at &CA00, which are those under the beam
;   row 6       loops between two interrupts of the MN1271's timer E
;   row 7       sound: timers C, D and F alone, then together
;   rows 8-12   the codes the keyboard's processor sends as keys are pressed
;   row 13      how often BREAK was pressed, and after it the three bytes for the last key and the two sticks
;   rows 14-15  every colour on every paper
;   rows 16-17  the 64 characters of the user's
;   rows 18-19  blocks of four colours
;   rows 20-23  the first 128 characters
        cpu 6800
RAMSTART equ $0000
RAMEND  equ $8000
USER    equ $C000
SCREEN  equ $C100
USER2   equ $C400
COLOURS equ $C500
VIDEOEND equ $C800
PORTA   equ $C801               ; the byte from the keyboard's processor
DIRB    equ $C802
PORTB   equ $C803               ; bit 0 takes the byte, bit 1 asks for more, bit 6 lets the click through
EDGES   equ $C80A
TIMERC  equ $C812
TIMERD  equ $C814
TIMERE  equ $C816
TIMERF  equ $C819
STATUS  equ $C81D
EDGEON  equ $C81E
TIMERON equ $C81F
BEAM    equ $CA00
CHARS   equ $D000
LOWER   equ $A000
IDLE    equ $C3
KEYROOM equ 80

MARK    equ $46                 ; the colours of the last row, and of nothing else

TICKS   equ $90
BREAKS  equ $91
SHOWN   equ $92                 ; the presses of BREAK that have been answered
ASKED   equ $93                 ; bytes still to come for the last question
ANSWER  equ $94                 ; three bytes
NEXT    equ $97                 ; the end of the codes
FROM    equ $99
CODES   equ $0200
STACK   equ $01FF

        org $E000
start:  sei
        include "../common/ram6800.asm"
        lds #STACK
        pshb
        ldx #VIDEOEND
        stx LIMIT
        ldx #USER
        jsr ramtest
        ldx #CHARS+$800
        stx LIMIT
        ldx #CHARS
        stab TICKS
        jsr ramtest
        orab TICKS
        pshb
        clr TICKS

; ---- the characters: ask, then take 2048 bytes and one more ----
        ldaa #IDLE-3
        staa PORTB
        ldaa #IDLE
        staa DIRB
        ldaa #IDLE-2
        staa PORTB
        ldaa #IDLE
        staa PORTB
        ldaa EDGES              ; forgets what came before
        ldx #CHARS
.receive: jsr receive
        staa 0,x
        inx
        cpx #CHARS+$800
        bne .receive
        jsr receive
        psha

        ldx #SCREEN
        ldaa #' '
.clear: staa 0,x
        inx
        cpx #SCREEN+$300
        bne .clear
        ldx #COLOURS
        ldaa #$07
.white: staa 0,x
        inx
        cpx #VIDEOEND
        bne .white
        ldaa #1
        staa BEAM               ; written, the border

        ldaa #3
        ldx #t_characters
        jsr line
        ldx #CHARS+font_first*8 ; our letters against the copy in this ROM
        stx NEXT
        ldx #font
        stx FROM
        clrb
.compare: ldx NEXT
        ldaa 0,x
        inx
        stx NEXT
        ldx FROM
        cmpa 0,x
        beq .alike
        orab #1
.alike: inx
        stx FROM
        cpx #font+font_count*8
        bne .compare
        jsr verdict
        ldx #t_switch
        jsr print
        ldx #t_fast
        pula
        tsta
        beq .speed
        ldx #t_slow
.speed: jsr print
        ldaa #2
        ldx #t_video
        jsr line
        pulb
        jsr verdict
        ldaa #1
        ldx #t_ram
        jsr line
        pulb
        jsr verdict
        clra
        ldx #t_title
        jsr line
        ldaa #4
        ldx #LOWER
        jsr line
        ldx #LOWER+$1FF0
        jsr print

; ---- the pictures at the foot of the screen ----
        ldx #COLOURS+14*32
        clra
.colour: staa 0,x
        inx
        inca
        cmpa #64
        bne .colour
        ldaa #$45
.usercolour: staa 0,x
        inx
        cpx #COLOURS+18*32
        bne .usercolour
        ldaa #$80
.block: staa 0,x
        adda #$1D
        oraa #$80
        inx
        cpx #COLOURS+20*32
        bne .block
        ldx #COLOURS+23*32
        ldaa #MARK
.mark:  staa 0,x
        inx
        cpx #VIDEOEND
        bne .mark
        ldx #SCREEN+14*32
        ldaa #'A'
.letters: staa 0,x
        inx
        cpx #SCREEN+16*32
        bne .letters
        ldaa #$20
.usercode: staa 0,x
        inx
        inca
        cpx #SCREEN+18*32
        bne .usercode
        clra
.blockcode: staa 0,x
        adda #$2B
        inx
        cpx #SCREEN+20*32
        bne .blockcode
        clra
.all:   staa 0,x
        inx
        inca
        bpl .all
        ldaa #$81
        ldx #USER
.shape: staa 0,x
        adda #$1D
        adca #0
        inx
        cpx #USER+256
        bne .shape
        ldx #USER2
.shape2: staa 0,x
        adda #$2B
        adca #0
        inx
        cpx #USER2+256
        bne .shape2

; ---- the beam ----
        ldaa #5
        ldx #t_loops
        jsr line
        jsr beam
        ldx #1500               ; past the row's eight lines
.past:  dex
        bne .past
        jsr beam
        jsr hexword

; ---- timer E's interrupt ----
        ldaa #6
        ldx #t_timer
        jsr line
        ldaa #$20
        staa TIMERE+1
        clr TIMERE+2
        ldaa #$0C               ; on, by 8
        staa TIMERE
        ldaa #$10
        staa TIMERON
        cli
        ldaa TICKS
.tick:  cmpa TICKS
        beq .tick
        ldaa TICKS
        ldx #0
.loops: inx
        cmpa TICKS
        beq .loops
        clr TIMERON
        clr TIMERE
        jsr hexword

; ---- the three voices ----
        ldaa #7
        ldx #t_sound
        jsr line
        ldaa #190               ; about 440 Hz
        staa TIMERC+1
        ldaa #151               ; 550
        staa TIMERD+1
        clr TIMERF+1
        ldaa #126               ; 660
        staa TIMERF+2
        ldaa #$0C
        staa TIMERC
        jsr pause
        clr TIMERC
        ldaa #$0C
        staa TIMERD
        jsr pause
        clr TIMERD
        ldaa #$0C
        staa TIMERF
        jsr pause
        ldaa #$0C
        staa TIMERC
        staa TIMERD
        jsr pause
        clr TIMERC
        clr TIMERD
        clr TIMERF

; ---- the keyboard, for ever ----
        ldx #CODES
        stx NEXT
        ldaa EDGES
        ldaa #1
        staa EDGEON
        ldaa #7
        ldx #t_done
        jsr print
keys:   ldaa #8
        ldx #t_empty
        jsr line
        ldx #CODES
.code:  cpx NEXT
        beq .shown
        ldaa 0,x
        inx
        jsr hex
        bra .code
.shown: ldaa BREAKS
        cmpa SHOWN
        beq .answer
        staa SHOWN
        ldaa #3
        staa ASKED
        ldaa #IDLE-2
        staa PORTB
        ldaa #IDLE
        staa PORTB
.answer: ldaa #13
        ldx #t_break
        jsr line
        ldaa BREAKS
        jsr hex
        ldx #t_sticks
        jsr print
        ldx #ANSWER
.byte:  ldaa 0,x
        inx
        jsr hex
        cpx #ANSWER+3
        bne .byte
        bra keys

; ---- the parts used above ----
; waits for a byte of the keyboard's processor and takes it; keeps X
receive:
        ldab EDGES
        bitb #1
        beq receive
take:   ldaa PORTA
        ldab #IDLE-1
        stab PORTB
        ldab #IDLE
        stab PORTB
        rts

; counts in X until the beam is on the last row
beam:   ldx #0
.look:  inx
        ldaa BEAM
        cmpa #MARK
        bne .look
        rts

; a fifth of a second
pause:  ldx #33000
.wait:  dex
        bne .wait
        rts

irq:    ldaa STATUS
        bita #$10
        beq .key
        inc TICKS
        ldaa TIMERE             ; reading takes the request away
.key:   ldaa EDGES
        bita #1
        beq .done
        bsr take
        ldab ASKED
        beq .typed
        ldab ANSWER+1
        stab ANSWER
        ldab ANSWER+2
        stab ANSWER+1
        staa ANSWER+2
        dec ASKED
        rti
.typed: ldx NEXT
        cpx #CODES+KEYROOM
        beq .done
        staa 0,x
        inx
        stx NEXT
.done:  rti

nmi:    inc BREAKS
        rti

        include "../common/text6800.asm"
        include "../common/font.asm"
t_title: db "VITRINE TEST ROM - JR-200",0
t_ram:  db "RAM ",0
t_video: db "VIDEO AND CHARACTER RAM ",0
t_characters: db "CHARACTERS ",0
t_switch: db "  SWITCH ",0
t_fast: db "2400",0
t_slow: db "600",0
t_loops: db "LOOPS A PICTURE ",0
t_timer: db "LOOPS A TICK OF TIMER E ",0
t_sound: db "SOUND: THREE VOICES",0
t_break: db "BREAKS ",0
t_sticks: db "  KEY AND STICKS ",0
t_done: db "  DONE",0
t_empty: db 0

stop:   rti
        org $FFF8
        dwbe irq,stop,nmi,start
