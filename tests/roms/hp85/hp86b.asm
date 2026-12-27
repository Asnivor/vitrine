; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's test ROM for the HP-86B: it stands for the system ROMs, ROM 0 and the three ROMs built in beside it, and
; the character ROM. It tests the RAM that the processor sees before it uses any, then the memory beyond through
; the extended memory controller's pointer, looks for the four ROMs through RSELEC, sends a byte to the HP-IB
; interface's processor and waits for its answer (see hpib.asm), counts its loops between two of
; a timer's interrupts, sounds the tone, and shows the code of every key pressed. The key G fills the graphics with
; a pattern and shows them.
;
;   python tools/testrom/asm.py tests/roms/hp85/hp86b.asm tests/roms/hp85/hp86b.bin

        cpu capricorn

GINTEN  equ $FF00
GINTDS  equ $FF01
KEYSTS  equ $FF02
KEYCOD  equ $FF03
CLKSTS  equ $FF0A
CLKDAT  equ $FF0B
RSELEC  equ $FF18
CRTSAD  equ $FFC0
CRTBAD  equ $FFC1
CRTSTS  equ $FFC2               ; bit 0 busy, bits 1-2 dark, bit 3 24 lines, bit 7 graphics
CRTDAT  equ $FFC3
PTR1    equ $FFC8               ; the memory controller's first pointer: three bytes
PTR1UP  equ $FFCA               ; memory through it, the pointer counting up
HPIBCR  equ $FF58               ; the HP-IB interface's translator: its flags and control
HPIBDT  equ $FF59               ; and its byte

RAM     equ $8000
RAM_END equ $FF00               ; of what the processor sees itself
STACK   equ $F000               ; it grows upwards
LINE    equ 80
GRAPHICS equ $10E0              ; where the dots start
DOT_BYTES equ 12000             ; 400 by 240

; registers: r20/r21 a character and scratch, r22 a text's address, r24 a place on the screen, r26 a counter,
; r31 a fault, r32 the timer's ticks, r33 a key has come, r34 loops counted, r36-r37 the interrupts' own,
; r44-r47 four bytes for a burst, r45-r47 a pointer's three

        org 0
        dw start
        dw start
        dw key_int              ; 0004: a key
        dw start
        dw timer_int            ; 0008: timer 0
        dw other_int
        dw other_int
        dw other_int
        dw other_int            ; 0010: the I/O modules
        dw key_int

start:  bin
        stbd r20,=GINTDS

; ---- the RAM that the processor sees, before any of it is used ----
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
        jmp .stack
.fault: ldb r31,=1
.stack: ldm r6,=STACK
        clb r32
        clb r33

        ldb r20,=$06
        stbd r20,=CRTSTS        ; dark while the first lines are written
        clm r24
        stmd r24,=CRTSAD
        ldm r22,=title
        jsb =say
        ldm r24,=LINE
        ldm r22,=ram_good
        tsb r31
        jzr .ram_said
        ldm r22,=ram_fault
.ram_said:
        jsb =say

; ---- beyond: the controller's memory starts at 8000 too, so 018000 is the first byte past the processor's 64K ----
        ldm r24,=2*LINE
        ldm r45,=$00,$80,$01
        stmd r45,=PTR1
        ldb r20,=$A5
        stbi r20,=PTR1UP
        ldb r20,=$5A
        stbi r20,=PTR1UP
        ldmd r45,=PTR1          ; the pointer has counted two
        ldm r22,=emc_fault
        cmb r45,=$02
        jnz .emc_said
        ldm r45,=$00,$80,$01
        stmd r45,=PTR1
        ldbi r20,=PTR1UP
        ldbi r21,=PTR1UP
        cmb r20,=$A5
        jnz .emc_said
        cmb r21,=$5A
        jnz .emc_said
        ldm r45,=$FF,$7F,$02    ; the last byte of 128K, and the one after it, which isn't there
        stmd r45,=PTR1
        ldb r20,=$3C
        stbi r20,=PTR1UP
        stbi r20,=PTR1UP
        ldm r45,=$FF,$7F,$02
        stmd r45,=PTR1
        ldbi r20,=PTR1UP
        ldbi r21,=PTR1UP
        cmb r20,=$3C
        jnz .emc_said
        cmb r21,=$FF
        jnz .emc_said
        ldm r22,=emc_good
.emc_said:
        jsb =say

; ---- the ROMs at 6000: each begins with its number ----
        ldm r24,=3*LINE
        ldm r22,=rom_fault
        clb r20
        jsb =rom_number
        jnz .rom_said
        ldb r20,=$01
        jsb =rom_number
        jnz .rom_said
        ldb r20,=$D0
        jsb =rom_number
        jnz .rom_said
        ldb r20,=$D1
        jsb =rom_number
        jnz .rom_said
        ldm r22,=rom_good
.rom_said:
        clb r20
        stbd r20,=RSELEC
        jsb =say

; ---- the HP-IB interface: its processor gives a byte back one greater ----
        ldm r24,=4*LINE
        ldm r22,=hpib_fault
        clb r20
        stbd r20,=HPIBCR        ; bit 7 held the processor still
        ldb r20,=$41
        stbd r20,=HPIBDT
        ldm r26,=$4000
.hpib:  ldbd r21,=HPIBCR
        jod .answer             ; bit 0: its byte is there
        dcm r26
        jnz .hpib
        jmp .hpib_said
.answer:
        ldbd r21,=HPIBDT
        cmb r21,=$42
        jnz .hpib_said
        ldm r22,=hpib_good
.hpib_said:
        jsb =say

        clb r20
        stbd r20,=CRTSTS        ; the picture on: sixteen lines

; ---- timer 0 every ten milliseconds, and the loops that fit between two of its interrupts ----
        ldb r20,=%00010100
        stbd r20,=CLKSTS
        ldm r44,=$10,0,0,0
        stmd r44,=CLKDAT
        ldb r20,=%00001010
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

; ---- the tone for five ticks ----
        ldb r20,=$41
        stbd r20,=KEYSTS
        ldb r21,r32
        adb r21,=5
.tone:  cmb r32,r21
        jnz .tone
        ldb r20,=$01
        stbd r20,=KEYSTS

; ---- the keys, for ever ----
        ldm r24,=6*LINE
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

; Is the ROM whose number is in r20 at 6000? The zero flag says yes.
rom_number:
        stbd r20,=RSELEC
        ldbd r21,=$6000
        cmb r21,r20
        rtn

say:    jsb =place
print:  pobd r20,+r22
        jzr .done
        jsb =putc
        jmp print
.done:  rtn

; The next byte goes to r24, once the last one has gone.
place:  ldbd r21,=CRTSTS
        jod place
        stmd r24,=CRTBAD
        rtn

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
; r20 to the screen: the chip is busy (bit 0) until the byte is in its memory.
putc:   ldbd r21,=CRTSTS
        jod putc
        stbd r20,=CRTDAT
        rtn

graphics:
        ldb r20,=$86
        stbd r20,=CRTSTS        ; dots, dark while they are written
        ldm r24,=GRAPHICS
        jsb =place
        ldm r26,=DOT_BYTES
.dot:   ldb r20,r26
        xrb r20,r27
        jsb =putc
        dcm r26
        jnz .dot
.last:  ldbd r21,=CRTSTS
        jod .last
        ldb r20,=$80
        stbd r20,=CRTSTS
        rtn

timer_int:
        sad
        icb r32
        ldb r36,=%00100000
        stbd r36,=CLKSTS
        pad
        rtn

key_int:
        sad
        ldbd r37,=KEYCOD
        ldb r33,=1
        ldb r36,=1
        stbd r36,=KEYCOD
        pad
        rtn

other_int:
        rtn

title:        db "VITRINE HP-86B TEST ROM",0
ram_good:     db "RAM GOOD",0
ram_fault:    db "RAM FAULT",0
emc_good:     db "MEMORY CONTROLLER GOOD, 128K",0
emc_fault:    db "MEMORY CONTROLLER FAULT",0
rom_good:     db "ROMS 0, 1, 320 AND 321 GOOD",0
rom_fault:    db "ROM FAULT",0
hpib_good:    db "HP-IB INTERFACE GOOD",0
hpib_fault:   db "HP-IB INTERFACE FAULT",0
timer_good:   db "TIMER GOOD, LOOPS: ",0
keys:         db "KEYS: ",0

; ---- the four ROMs that RSELEC brings to 6000, in the file one after another ----
        org $6000
        db $00,$FF
        ds $8000-$,$FF
        db $01,$FE
        ds $A000-$,$FF
        db $D0,$2F
        ds $C000-$,$FF
        db $D1,$2E
        ds $E000-$,$FF

; ---- the characters: ten rows each, the leftmost dot in bit 7; ours are 32 to 95 ----
        org $E000
        ds 32*10
        font 10
        ds 32*10
