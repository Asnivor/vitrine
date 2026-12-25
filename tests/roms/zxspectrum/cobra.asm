; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the CoBra: what stands in for BASIC's EPROM. cobra_boot.asm copies it into the RAM that is at
; $0000 in CP/M's memory map. It writes what it finds on the screen and, as characters, in RAM at LOG:
;   the RAM as the boot EPROM found it; CP/M's map, where $0000 can be written; the loops from one frame's interrupt to
;   the next, by the CTC's channel 3; the disk controller's status, two units' states, and the interrupt that the CTC's
;   channel 0 makes of the controller's at the end of a recalibration; then BASIC's map, where $0000 can't be written
;   and the frame's interrupt is the video's own. At the end, in CP/M's map again, the picture that is 320 dots wide.
        cpu z80
LOG     equ $B800               ; everything printed
VARS    equ $BE00
FRAMES  equ VARS                ; frame interrupts so far
CURX    equ VARS+2
CURY    equ VARS+3
LOGP    equ VARS+4
SEEKS   equ VARS+6
STACK   equ VARS
RESULTS equ $3FF0
CTC0    equ $E3
CTC3    equ $FB
COUNTER equ $D7                 ; an interrupt, a rising edge, and the count to follow
STATUS  equ $F5
DATA    equ $FD
VECTORS equ $3E

        org $0000
        jp $0100

        org $0038
        push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        pop hl
        pop af
        ei
        ret

        org $0100
        ld sp,STACK
        ld hl,$4000
        ld de,$4001
        ld bc,$17FF
        ld (hl),0
        ldir
        inc hl
        inc de
        ld (hl),$38             ; black on white
        ld bc,$02FF
        ldir
        ld hl,LOG
        ld de,LOG+1
        ld bc,$063F             ; and the variables
        ld (hl),0
        ldir
        ld hl,LOG
        ld (LOGP),hl
        ld hl,t_title
        call print
        ld hl,t_ram
        call print
        ld a,(RESULTS)
        call verdict
        ld hl,t_behind
        call print
        ld a,(RESULTS+1)
        call verdict
        ld hl,t_apart
        call print
        ld a,(RESULTS+2)
        call verdict

; ---- CP/M's map ----
        ld hl,t_cpm
        call print
        ld hl,$3F80
        ld (hl),$5A
        ld a,(hl)
        sub $5A
        call verdict

        ld hl,$3E00+$F8         ; channel 0's vector, and channel 3's
        ld de,seek_over
        ld (hl),e
        inc hl
        ld (hl),d
        ld l,$FE
        ld de,frame
        ld (hl),e
        inc hl
        ld (hl),d
        ld a,VECTORS
        ld i,a
        im 2
        ld a,$F8
        out (CTC0),a
        ld a,COUNTER
        out (CTC3),a
        ld a,1
        out (CTC3),a
        ld hl,t_loops
        call print
        ei
        call count_code
        call hexword
        di
        ld a,$03                ; channel 3 stops
        out (CTC3),a

; ---- the disk controller ----
        ld hl,t_fdc
        call print
        in a,(STATUS)
        call hex
        ld hl,t_units
        call print
        ld a,2
        call unit
        ld a,' '
        call putc
        xor a
        call unit
        ld hl,t_seek
        call print
        ld a,COUNTER
        out (CTC0),a
        ld a,1
        out (CTC0),a
        ld a,$07                ; recalibrate unit 2
        call send
        ld a,$02
        call send
        ei
        ld bc,0
.wait:  ld a,(SEEKS)
        or a
        jr nz,.over
        dec bc
        ld a,b
        or c
        jr nz,.wait
.over:  di
        ld a,(SEEKS)
        call hex
        ld a,' '
        call putc
        ld a,$08                ; sense interrupt status
        call send
        call receive
        call hex
        call receive
        call hex
        ld a,$03
        out (CTC0),a

; ---- BASIC's map ----
        ld a,$07
        out ($FE),a
        ld ix,.basic
        jp switch
.basic: ld hl,t_basic
        call print
        ld hl,$3F80             ; its RAM can't be written now
        ld (hl),$A5
        ld a,(hl)
        sub $5A
        call verdict
        ld hl,t_loops
        call print
        im 1
        ei
        call count_code
        call hexword
        di
        ld hl,t_done
        call print

; ---- the wide picture ----
        ld a,$67
        out ($FE),a
        ld ix,.wide
        jp switch
.wide:  ld hl,$6000
        ld de,$6001
        ld bc,$17FF
        ld (hl),$AA
        ldir
        inc hl
        inc de
        ld (hl),$16             ; yellow on red
        ld bc,$02FF
        ldir
.stop:  jr .stop

; what unit A says of itself, printed
unit:   push af
        ld a,$04
        call send
        pop af
        call send
        call receive
        jp hex

send:   push af
.wait:  in a,(STATUS)
        and $C0
        cp $80
        jr nz,.wait
        pop af
        out (DATA),a
        ret

receive:
        in a,(STATUS)
        and $C0
        cp $C0
        jr nz,receive
        in a,(DATA)
        ret

frame:  push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        pop hl
        pop af
        ei
        reti

seek_over:
        push hl
        ld hl,SEEKS
        inc (hl)
        pop hl
        ei
        reti

        include "../common/zx48_count.asm"

t_title: db "VITRINE TEST ROM - COBRA",10,10,0
t_ram:  db "RAM ",0
t_behind: db 10,"RAM BEHIND THE SCREEN ",0
t_apart: db 10,"APART ",0
t_cpm:  db 10,"CP/M MAP, RAM AT 0000 ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_fdc:  db 10,"DISK CONTROLLER ",0
t_units: db 10,"UNITS 2 AND 0: ",0
t_seek: db 10,"RECALIBRATED ",0
t_basic: db 10,"BASIC MAP, ROM AT 0000 ",0
t_done: db 10,"DONE",10,0

        org $0780
        include "cobra_switch.asm"

        include "../common/zx48_screen.asm"
