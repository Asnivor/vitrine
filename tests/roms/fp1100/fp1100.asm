; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the FP-1100: the Z80's 4K, nine times over; second.asm is the other processor's. It tests the 64K,
; asks after the other's memory, counts loops between its interrupts, looks at the disk pack, has it show the picture's
; colours, planes and sizes and ring the bell, and then shows every key.
        cpu z80
MASK    equ $FF80               ; which sources may interrupt, and bit 7 interrupts the second processor
BANK    equ $FFA0               ; bit 1: RAM for the ROM
SEND    equ $FFC0
PACK    equ $FF00
FDC     equ $04
FDCDATA equ $05
VARS    equ $F000
MASKED  equ VARS+8
PHASE   equ VARS+9
HELD    equ VARS+32
REPORT  equ $F100
STACK   equ $F800
RUN     equ $F800
LINES   equ 13

        org $0000
        di
        ld d,$90
        ld c,$70
        ld ix,tested
        jp ram_test
        org $0066
        retn

tested: ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,behind            ; the RAM where the ROM is, from a copy of the test
        ld de,RUN
        ld bc,behind_end-behind
        ldir
        ld hl,ram_test
        ld bc,ram_test_end-ram_test
        ldir
        ld d,0
        ld c,$90
        call RUN
        pop hl
        or h
        push af
        ld a,$10
        ld (MASKED),a
        ld a,vector/256
        ld i,a
        im 2
        ei

        ld a,$B1                ; the picture cleared to each colour
.clear: push af
        call tell
        ld b,3
        call wait
        pop af
        inc a
        cp $B8
        jr nz,.clear
        ld a,$B0
        call tell
        ld a,$A1
        call tell
        ld hl,t_title
        call print
        pop af
        or a
        call verdict
        ld hl,t_second
        call print
        ld a,$F1
        call tell
        or a
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_switches
        call print
        ld a,$F0
        call tell
        call hex
        ld hl,t_disk
        call print
        ld bc,PACK
        in a,(c)
        call hex
        ld a,' '
        call putc
        call fdc_test
        ld a,$F2
        call tell
        ld hl,t_letters
        call print
        ld hl,shows
.show:  ld a,(hl)
        inc hl
        or a
        jr z,.shown
        call tell
        ld b,10
        call wait
        jr .show
.shown: ld hl,t_done
        call print
        jp matrix

shows:  db $CD,$CE,$CF          ; the lights
        db $C1,$C0              ; the bell
        db $81,$82,$84,$97,$A4,$87
        db $F4,$F3,$F5,$8F,$F3,$87,$A1,0

behind: ld bc,BANK
        ld a,2
        out (c),a
        ld c,$90
        ld ix,RUN+.back-behind
        jr behind_end
.back:  ld bc,BANK
        xor a
        out (c),a
        ld a,e
        ret
behind_end:

; The command A for the second processor; its answer is in A
tell:   push bc
        push de
        ld bc,SEND
        out (c),a
        ld bc,MASK
        ld a,(MASKED)
        or $80
        out (c),a
        ld a,(PHASE)
        xor $80
        ld (PHASE),a
        ld d,a
.wait:  in a,(c)
        ld e,a
        xor d
        and $80
        jr nz,.wait
        ld a,(MASKED)
        out (c),a
        ld a,e
        and $7F
        pop de
        pop bc
        ret
putscr: push af
        call tell
        pop af
        ret
readline:
        ld a,c
        add a,$E0
        call tell
        rlca
        rlca
        rlca
        rlca
        ld e,a
        ld a,c
        add a,$D0
        call tell
        or e
        cpl
        ret

t_title: db "VITRINE TESTS THE FP-1100",13,"RAM 64K ",0
t_second: db 13,"SECOND PROCESSOR'S MEMORY ",0
t_loops: db 13,"LOOPS A TICK ",0
t_switches: db 13,"SWITCHES ",0
t_disk: db 13,"DISK PACK ",0
t_letters: db 13," !",$22,"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\]^_",0
t_done: db 13,"DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_tick.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_upd765.asm"
        include "../common/z80_matrix.asm"
read_line equ readline          ; keys_look isn't used
at_line equ readline
key_wanted equ HELD
KEYLINES equ LINES
        ds $0FF0-$,$FF
vector: dw tick,tick,tick,tick,tick
