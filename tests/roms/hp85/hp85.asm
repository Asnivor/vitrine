; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's test ROM for the HP-85: it stands for the system ROMs (0000-5FFF and ROM 0 at 6000) and the two
; character ROMs, where HP's may not be. It tests the RAM before it uses any, says how much there is, looks at
; ROM 0 and the drawer through RSELEC, counts its loops between two of a timer's interrupts, sounds the tone and
; the speaker, reads the tape unit's status, prints a line, and then shows the code of every key pressed. The key G
; fills the graphics with a pattern and shows them.
;
;   python tools/testrom/asm.py tests/roms/hp85/hp85.asm tests/roms/hp85/hp85.bin

        cpu capricorn

GINTEN  equ $FF00
GINTDS  equ $FF01
KEYSTS  equ $FF02
KEYCOD  equ $FF03
CRTSAD  equ $FF04
CRTBAD  equ $FF05
CRTSTS  equ $FF06               ; CRTCTL when written
CRTDAT  equ $FF07
TAPSTS  equ $FF08
CLKSTS  equ $FF0A
CLKDAT  equ $FF0B
PRTLEN  equ $FF0C
PRTSTS  equ $FF0E               ; PRTCTL when written
PRTDAT  equ $FF0F
RSELEC  equ $FF18

RAM     equ $8000
RAM_END equ $C000               ; of the 16K that every machine has
STACK   equ $BE00               ; it grows upwards
LINE    equ 64                  ; a line of the text, in the nibbles that the CRT's addresses count
GRAPHICS equ $1000              ; where the dots start
DOT_BYTES equ 6144              ; 256 by 192

; registers: r20/r21 a character and scratch, r22 a text's address, r24 a place on the screen, r26 a counter,
; r30 the RAM's size, r31 its fault, r32 the timer's ticks, r34 loops counted, r36-r37 the interrupts' own,
; r33 a key has come, r44-r47 four bytes for a burst

        org 0
        dw start                ; the reset
        dw start
        dw key_int              ; 0004: a key
        dw start
        dw timer_int            ; 0008: timer 0
        dw other_int            ; 000A-000E: timers 1 to 3
        dw other_int
        dw other_int
        dw other_int            ; 0010: the I/O modules
        dw key_int              ; 0012

start:  bin
        stbd r20,=GINTDS

; ---- the RAM, before any of it is used: every byte gets a value made of its address ----
        ldm r22,=RAM
.fill:  ldb r20,r22
        xrb r20,r23
        pubd r20,+r22
        cmm r22,=RAM_END
        jnz .fill
        ldm r22,=RAM
.check: ldb r20,r22
        xrb r20,r23
        pobd r21,+r22
        cmb r21,r20
        jnz .fault
        cmm r22,=RAM_END
        jnz .check
        clb r31
        jmp .size
.fault: ldb r31,=1
.size:  ldb r30,=$16            ; 16K, unless the module's first byte keeps what is put there
        ldb r20,=$5A
        stbd r20,=RAM_END
        ldbd r21,=RAM_END
        cmb r21,r20
        jnz .small
        ldb r30,=$32
.small: ldm r6,=STACK
        clb r32
        clb r33

; ---- the lines that need nothing but the screen, written while the picture is wiped out ----
        ldb r20,=$02
        stbd r20,=CRTSTS
        clm r24
        stmd r24,=CRTSAD
        ldm r22,=title
        jsb =say
        ldm r24,=LINE
        tsb r31
        jzr .good
        ldm r22,=ram_fault
        jsb =say
        jmp .rom
.good:  ldm r22,=ram_good
        jsb =say
        ldb r20,r30
        jsb =hex

.rom:   ldm r24,=2*LINE
        clb r20
        stbd r20,=RSELEC        ; ROM 0 begins with its number and the number inverted
        ldbd r20,=$6000
        ldbd r21,=$6001
        ldm r22,=rom_fault
        tsb r20
        jnz .rom_said
        cmb r21,=$FF
        jnz .rom_said
        ldm r22,=rom_good
.rom_said:
        jsb =say
        ldm r24,=3*LINE
        ldb r20,=$FF
        stbd r20,=RSELEC        ; a number that no ROM has: nothing answers
        ldbd r20,=$6000
        clb r21
        stbd r21,=RSELEC
        ldm r22,=drawer_empty
        cmb r20,=$FF
        jzr .drawer_said
        ldm r22,=drawer_rom
.drawer_said:
        jsb =say

        ldm r24,=4*LINE
        ldm r22,=tape_out
        ldbd r20,=TAPSTS        ; a cartridge shows from the second look on
        ldbd r20,=TAPSTS
        anm r20,=$01,$00
        jzr .tape_said
        ldm r22,=tape_in
.tape_said:
        jsb =say

        clb r20
        stbd r20,=CRTSTS        ; the picture on

; ---- timer 0 every ten milliseconds, and the loops that fit between two of its interrupts ----
        ldb r20,=%00010100      ; stopped and cleared
        stbd r20,=CLKSTS
        ldm r44,=$10,0,0,0      ; the limit, eight digits of BCD
        stmd r44,=CLKDAT
        ldb r20,=%00001010      ; started, with its interrupt
        stbd r20,=CLKSTS
        stbd r20,=GINTEN
        clm r34
.first: tsb r32
        jzr .first
.count: icm r34
        cmb r32,=2
        jnc .count
        ldm r24,=5*LINE
        ldm r22,=timer_good
        jsb =say
        ldb r20,r35
        jsb =hex
        ldb r20,r34
        jsb =hex

; ---- the tone for five ticks, then one step of the speaker ----
        ldb r20,=$41            ; key interrupts on, and the tone
        stbd r20,=KEYSTS
        ldb r21,r32
        adb r21,=5
.tone:  cmb r32,r21
        jnz .tone
        ldb r20,=$21
        stbd r20,=KEYSTS
        ldb r20,=$01
        stbd r20,=KEYSTS

; ---- a line on the paper ----
        clb r20
        stbd r20,=PRTSTS        ; characters
        ldb r20,=4
        stbd r20,=PRTLEN
        ldm r44,='T','E','S','T'
        stmd r44,=PRTDAT
        ldm r24,=6*LINE
        ldm r22,=printed
        jsb =say

; ---- the keys, for ever ----
        ldm r24,=7*LINE
        ldm r22,=keys
        jsb =say
.keys:  tsb r33
        jzr .keys
        clb r33
        ldb r20,r37
        cmb r20,='G'
        jnz .show
        jsb =graphics
        jmp .keys
.show:  jsb =hex
        ldb r20,=' '
        jsb =putc
        jmp .keys

; ---- the subroutines ----

; Puts the text at r22 on the screen at r24.
say:    jsb =place
print:  pobd r20,+r22
        jzr .done
        jsb =putc
        jmp print
.done:  rtn

; The next byte goes to r24 (in nibbles), once the last one has gone.
place:  ldbd r21,=CRTSTS
        jng place
        stmd r24,=CRTBAD
        rtn

; r20 as two hexadecimal digits.
hex:    ldb r26,r20
        lrb r20
        lrb r20
        lrb r20
        lrb r20
        jsb =hex_digit
        ldb r20,r26
        anm r20,=$0F,$00
hex_digit:
        cmb r20,=10
        jnc .number
        adb r20,=7
.number:
        adb r20,='0'
; r20 to the screen: the CRT's chip takes a byte when the picture isn't being drawn, and is busy until then.
putc:   ldbd r21,=CRTSTS
        jng putc
        stbd r20,=CRTDAT
        rtn

; The dots, each byte made of its count, and then shown.
graphics:
        ldb r20,=$82
        stbd r20,=CRTSTS        ; dots, wiped out while they are written
        ldm r24,=GRAPHICS
        jsb =place
        stmd r24,=CRTSAD
        ldm r26,=DOT_BYTES
.dot:   ldb r20,r26
        xrb r20,r27
        jsb =putc
        dcm r26
        jnz .dot
        ldb r20,=$80
        stbd r20,=CRTSTS
        rtn

; ---- the interrupts ----
timer_int:
        sad
        icb r32
        ldb r36,=%00100000      ; timer 0's interrupt is answered
        stbd r36,=CLKSTS
        pad
        rtn

key_int:
        sad
        ldbd r37,=KEYCOD
        ldb r33,=1
        ldb r36,=1
        stbd r36,=KEYCOD        ; taken: the next key may come
        pad
        rtn

other_int:
        rtn

title:        db "VITRINE HP-85 TEST ROM",0
ram_good:     db "RAM GOOD, K: ",0
ram_fault:    db "RAM FAULT",0
rom_good:     db "ROM 0 GOOD",0
rom_fault:    db "ROM 0 FAULT",0
drawer_empty: db "DRAWER EMPTY",0
drawer_rom:   db "DRAWER HAS A ROM",0
tape_out:     db "TAPE OUT",0
tape_in:      db "TAPE IN",0
timer_good:   db "TIMER GOOD, LOOPS: ",0
printed:      db "PRINTED: TEST",0
keys:         db "KEYS: ",0

; ---- ROM 0, which RSELEC brings to 6000 ----
        org $6000
        db $00,$FF
        db "VITRINE ROM 0"
        ds $8000-$,$FF

; ---- the screen's characters: eight rows each, the leftmost dot in bit 7; ours are 32 to 95 ----
        org $8000
        ds 32*8
        font 8
        ds 32*8

; ---- the printer's characters, eight columns each: none, so the paper stays white under what is printed ----
        org $8400
        ds $400
