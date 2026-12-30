; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Stands in for the ROM of Radofin's Hobby Module, 2K: tries the module's memory, sees that a cartridge's isn't there,
; writes a square wave to the tape, and goes to the program that its place for the start address names, after it has
; put 0900 there itself with the instruction at $003B, as the real one does.
; What was found is text at $0980.
        cpu 2650
TAPEOUT equ $1DFF
TAPEIN  equ $19BF
GROUND  equ $1FC6
START   equ $08BE
TEXT    equ $0980

        org 0
        ppsu $20
        cpsl $FF
        ppsl $02
        lodi r1,0               ; the last page: 0900 up to 0980 may have a program
fill:   lodz r1
        eori r0,$5A
        stra r0,$0F00,r1
        birr r1,fill
check:  lodz r1
        eori r0,$5A
        coma r0,$0F00,r1
        bcfr eq,bad
        birr r1,check
        bctr un,begin
bad:    halt
        org $35
begin:  eorz r0
        lodi r1,9
        stra r1,START
        stra r0,START+1         ; at 003B
        lodi r1,0
        lodi r2,12
copy:   loda r0,words,r1
        stra r0,TEXT,r1
        addi r1,1
        bdrr r2,copy
        loda r0,$1800           ; nobody
        comi r0,$FF
        bcfr eq,bad
        loda r0,TAPEIN
        stra r0,TEXT+15
        lodi r2,100
wave:   lodi r0,$FF
        stra r0,TAPEOUT
        lodi r1,8
high:   bdrr r1,high
        stra r1,TAPEOUT
        lodi r1,8
low:    bdrr r1,low
        bdrr r2,wave
        bcta un,*START
words:  db "MODULE RAM  "
