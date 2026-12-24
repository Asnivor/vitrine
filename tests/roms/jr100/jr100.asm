; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the National JR-100 and the Panasonic JR-100U: 8K in the place of their ROM. The hardware
; reads its characters from the first 1K. It draws what it finds:
;   row 0       the title
;   row 1       the first 16K of RAM, tested before there is a stack, and the 16K of the expansion
;   row 2       the memory of the picture and of the user's characters
;   row 3       the six instructions that Fujitsu added to the 6800
;   row 4       loops counted in 20000 cycles of the 6522's timer 1: the processor's speed
;   row 5       the speaker: three tones of timer 1
;   row 6       the pulses of timer 1's output that timer 2 counts on the pin beside it
;   row 7       loops while the shift register, which writes the cassette, sends a byte
;   rows 8-16   the keyboard's nine lines, bit 0 to 4, 1 = pressed, each key kept once it has been seen; then the stick
;   rows 18-21  the ROM's 128 characters
;   row 22      32 codes with bit 7 set: inverted at first, and at the end the user's characters
        cpu 6800
RAMSTART equ $0000
RAMEND  equ $4000
USER    equ $C000
SCREEN  equ $C100
VIDEOEND equ $C400
PORTB   equ $C800
PORTA   equ $C801
DIRB    equ $C802
DIRA    equ $C803
T1LOW   equ $C804
T1HIGH  equ $C805
T2LOW   equ $C808
T2HIGH  equ $C809
SHIFTER equ $C80A
CONTROL equ $C80B
FLAGS   equ $C80D
STICK   equ $CC02
EXPANSION equ $4000

SEEN    equ $90                 ; nine lines of keys, and the stick
CELL    equ $9C
STACK   equ $01FF

        org $E000
; ---- the characters the hardware shows: a pattern for each block of codes without letters ----
        ds 64,$11
        ds 64,$33
        ds 64,$0F
        ds 64,$AA
        include "../common/font.asm"
        ds 64,$55
        ds 64,$F0
        ds 64,$CC
        ds 64,$FF

start:  sei
        include "../common/ram6800.asm"
        lds #STACK
        pshb
        ldx #VIDEOEND
        stx LIMIT
        ldx #USER
        jsr ramtest
        pshb
        ldx #SCREEN
        ldaa #' '
.clear: staa 0,x
        inx
        cpx #VIDEOEND
        bne .clear
        ldaa #$0F
        staa DIRA
        ldaa #$20               ; bit 5 chooses the user's characters
        staa DIRB
        clr PORTB
        clr CONTROL

        clra
        ldx #t_title
        jsr line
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
        ldx #t_expansion
        jsr print
        ldaa #$5A               ; an open bus doesn't keep it
        staa EXPANSION
        cmpa EXPANSION
        beq .fitted
        ldx #t_none
        jsr print
        bra .instructions
.fitted: ldx #$8000
        stx LIMIT
        ldx #EXPANSION
        jsr ramtest
        jsr verdict

; ---- the MB8861's own instructions ----
.instructions:
        ldaa #3
        ldx #t_mb8861
        jsr line
        clrb
        ldx #CELL
        ldaa #$3C
        staa CELL
        db $71,$1E,0            ; NIM #1E,0,X
        ldaa CELL
        cmpa #$1C
        beq .oim
        orab #1
.oim:   db $72,$81,0            ; OIM
        ldaa CELL
        cmpa #$9D
        beq .xim
        orab #2
.xim:   db $75,$0F,0            ; XIM
        ldaa CELL
        cmpa #$92
        beq .tmm
        orab #4
.tmm:   db $7B,$6D,0            ; TMM: none of these bits is set
        beq .adx
        orab #8
.adx:   ldx #$12F0
        db $EC,$20              ; ADX #20
        cpx #$1310
        beq .adx2
        orab #16
.adx2:  ldx #$0102
        stx CELL
        ldx #$1310
        db $FC,0,CELL           ; ADX with the word at an address
        cpx #$1412
        beq .told
        orab #32
.told:  jsr verdict

; ---- the processor's speed against the 6522's clock ----
        ldaa #4
        ldx #t_loops
        jsr line
        ldaa #lo(20000)
        staa T1LOW
        ldaa #hi(20000)
        staa T1HIGH
        ldx #0
        ldaa #$40
.loops: inx
        bita FLAGS
        beq .loops
        jsr hexword

; ---- the speaker ----
        ldaa #5
        ldx #t_sound
        jsr line
        ldaa #$C0               ; timer 1 goes on by itself and turns pin 7 round
        staa CONTROL
        ldaa #8                 ; half periods of 2048, 1024 and 512 cycles
        jsr tone
        ldaa #4
        jsr tone
        ldaa #2
        jsr tone

; ---- pin 7 goes to pin 6, on which timer 2 can count ----
        ldaa #6
        ldx #t_pulses
        jsr line
        ldaa #$E0
        staa CONTROL
        ldaa #200
        staa T1LOW
        clr T1HIGH
        ldaa #$FF
        staa T2LOW
        staa T2HIGH
        ldx #4000
.wait:  dex
        bne .wait
        ldaa T2LOW
        clr CONTROL
        coma                    ; it counts down from FFFF
        jsr hex

; ---- the shift register ----
        ldaa #7
        ldx #t_shift
        jsr line
        ldaa #$14               ; out, at timer 2's rate
        staa CONTROL
        ldaa #100
        staa T2LOW
        clr T2HIGH
        ldaa #$A5
        staa SHIFTER
        ldx #0
        ldaa #$04
.shifting: inx
        cpx #$1000              ; it never finished
        beq .sent
        bita FLAGS
        beq .shifting
.sent:  clr CONTROL
        jsr hexword

; ---- every character ----
        ldx #SCREEN+18*32
        clra
.all:   staa 0,x
        inx
        inca
        cpx #SCREEN+23*32       ; the last 32 are the first with bit 7
        bne .all
        ldx #USER
        ldaa #$81
.user:  staa 0,x
        adda #$1D
        adca #0
        inx
        cpx #SCREEN
        bne .user
        ldaa #30
        jsr pause
        ldaa #$20
        staa PORTB
        ldaa #23
        ldx #t_done
        jsr line

; ---- the keyboard and the stick, for ever ----
keys:   ldaa #8
        ldx #t_keys
        jsr line
        clra
        staa CELL
        ldx #SEEN
.line:  ldaa CELL
        staa PORTA
        ldaa PORTB
        coma
        anda #$1F
        oraa 0,x
        staa 0,x
        jsr bits5
        ldaa CURSOR+1           ; the same place a row further down
        adda #32-5
        staa CURSOR+1
        bcc .same
        inc CURSOR
.same:  inx
        inc CELL
        ldaa CELL
        cmpa #9
        bne .line
        ldaa #17
        stx SOURCE
        ldx #t_stick
        jsr line
        ldaa STICK
        oraa SEEN+9
        staa SEEN+9
        jsr bits8
        bra keys

; half a period of A * 256 cycles, for about a fifth of a second
tone:   clr T1LOW
        staa T1HIGH
        ldaa #12
; A times 1/70 of a second
pause:  ldx #1600
.wait:  dex
        bne .wait
        deca
        bne pause
        rts

        include "../common/text6800.asm"
t_title: db "VITRINE TEST ROM - JR-100",0
t_ram:  db "RAM ",0
t_expansion: db " EXPANSION ",0
t_none: db "NONE",0
t_video: db "VIDEO RAM ",0
t_mb8861: db "MB8861 ",0
t_loops: db "LOOPS IN 20000 CYCLES ",0
t_sound: db "SOUND: THREE TONES",0
t_pulses: db "PULSES COUNTED ",0
t_shift: db "SHIFT REGISTER, LOOPS ",0
t_keys: db "KEYS  ",0
t_stick: db "STICK ",0
t_done: db "DONE",0

stop:   rti
        org $FFF8
        dwbe stop,stop,stop,start
