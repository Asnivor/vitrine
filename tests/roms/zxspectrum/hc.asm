; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for ICE Felix's HC computers, 48K: the 16K where BASIC is; the CP/M half of an HC-91's or an
; HC-2000's EPROM, a mark in its upper 8K; and the disk interface's 16K, which answers from $0008 to $0700. It writes
; what it finds on the screen and, as characters, in RAM at LOG:
;   the RAM; the loops from one interrupt to the next (nothing delays them, at either address); whether port $7E is
;   there, and with it the RAM below $4000, both halves of the EPROM at $E000 and the RAM moved by $C5 and $C7; the
;   interface's own RAM, its drives' timer and its controller; then, where port $7E is, the screen is moved to $C000,
;   the port locked and the old screen filled, so that the picture shows which one is seen.
        cpu z80
LOG     equ $B800               ; everything printed
VARS    equ $BE00
FRAMES  equ VARS                ; frame interrupts so far
CURX    equ VARS+2
CURY    equ VARS+3
LOGP    equ VARS+4
SPARE   equ VARS+6
HASCPM  equ VARS+8
STACK   equ VARS
HIGH    equ $9000               ; code that runs in RAM
LOW     equ $7000               ; where Sinclair's ULA would delay it
MARK0   equ $A9                 ; at $2000 of the EPROM's halves
MARK1   equ $5C
CONFIG  equ $7E                 ; bits: which half, at $E000, lock, screen at $C000
STRAIGHT equ $C5
SHIFTED equ $C7
LATCH   equ $07                 ; the drives': TC, drive 1, drive 2, hold, run
STATUS  equ $85

        org $0000
        di
        jp begin
        org $0008               ; the interface's ROM answers here if it is fitted
        xor a
        ret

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

        org $0080
begin:  ld a,7
        out ($FE),a
; ---- memory, before there is a stack ----
        ld hl,$4000
        ld de,$C000
        exx
        ld hl,$4000
        ld de,$C000
        exx
        ld ix,.tested
        jp ramtest
.tested:
        ld sp,STACK
        push af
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
        im 1
        ld hl,t_title
        call print
        ld hl,t_ram
        call print
        pop af
        call verdict
        ld hl,ramcode
        ld de,HIGH
        ld bc,ramcode_end-ramcode
        ldir
        ld hl,count_code
        ld de,LOW
        ld bc,count_end-count_code
        ldir

; ---- time ----
        ld hl,t_loops
        call print
        ei
        call HIGH+count_code-ramcode
        call hexword
        ld hl,t_low_ram
        call print
        call LOW
        call hexword
        di

; ---- CP/M's logic ----
        ld hl,t_logic
        call print
        call HIGH+half0-ramcode
        cp MARK0
        ld a,1
        jr z,.logic
        xor a
.logic: ld (HASCPM),a
        or a
        ld hl,t_no
        jr z,.say
        ld hl,t_yes
.say:   call print
        ld a,(HASCPM)
        or a
        jr z,interface
        ld hl,t_half
        call print
        call HIGH+half1-ramcode
        sub MARK1
        call verdict
        ld hl,t_low
        call print
        call HIGH+lowram-ramcode
        call verdict
        ld hl,t_shift
        call print
        call HIGH+shift-ramcode
        call verdict

; ---- the disk interface ----
interface:
        ld hl,t_interface
        call print
        rst $08                 ; 0: nothing fitted; 1: its RAM is good; 2: a fault
        or a
        ld hl,t_no
        jr nz,.fitted
        call print
        jr finish
.fitted:
        dec a
        call verdict
        ld hl,t_timer
        call print
        xor a                   ; reset
        out (LATCH),a
        ld a,$1A                ; drive 1, held
        out (LATCH),a
        in a,(LATCH)
        and 1
        ld b,a
        ld a,$12                ; let go: the drives stay for 1.7 seconds
        out (LATCH),a
        in a,(LATCH)
        and 1
        or b
        ld hl,0
        ld (FRAMES),hl
        ei
        push af
.wait:  halt
        ld a,(FRAMES)
        cp 200
        jr z,.over
        in a,(LATCH)
        and 1
        jr z,.wait
.over:  di
        pop af
        call verdict
        ld a,' '
        call putc
        ld a,(FRAMES)
        call hex
        ld hl,t_fdc
        call print
        in a,(STATUS)
        sub $80
        call verdict

finish: ld hl,t_done
        call print
        ld a,(HASCPM)
        or a
        jr z,.stay
        ld hl,$4000
        ld de,$C000
        ld bc,$1B00
        ldir
        ld a,$0C                ; the screen at $C000, and no more changes
        out (CONFIG),a
        xor a
        out (CONFIG),a
        ld hl,$4000
        ld de,$4001
        ld bc,$1AFF
        ld (hl),$AA
        ldir
.stay:  ei
.stop:  halt
        jr .stop

; ---- what runs from RAM: nothing in it calls the ROM ----
ramcode:
; The loops from one interrupt to the next, in HL.
count_code:
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(FRAMES)
        cp l
        jr z,.loop
        ex de,hl
        ret
count_end:

; A: what is at $E000 with the EPROM there
half0:  ld a,$02
        jr half
half1:  ld a,$03
half:   out (CONFIG),a
        ld a,($E000)
        ld b,a
        xor a
        out (CONFIG),a
        ld a,b
        ret

; the 16K of RAM at $0000 that is there with the EPROM out of the way
lowram: ld a,$02
        out (CONFIG),a
        ld hl,$0000
        ld de,$4000
        exx
        ld hl,$0000
        ld de,$4000
        exx
        ld ix,HIGH+.back-ramcode
        jr lowtest
.back:  ld b,a
        xor a
        out (CONFIG),a
        ld a,($0008)            ; and BASIC's ROM is back
        sub $AF
        or b
        ret
        include "../common/z80_ram.asm"
lowtest equ ramtest

; $C7: the RAM of $E000 is at $C000 too, and there is no ROM
shift:  ld hl,$C000
        ld (hl),$11
        ld a,$22
        ld ($E000),a
        out (SHIFTED),a
        ld a,(hl)
        sub $22
        ld b,a
        ld a,($0000)
        inc a
        or b
        ld b,a
        out (STRAIGHT),a
        ld a,(hl)
        sub $11
        or b
        ret
ramcode_end:

putc:   push hl
        push de
        push bc
        push af
        ld hl,(LOGP)
        ld (hl),a
        inc hl
        ld (LOGP),hl
        cp 10
        jr z,.newline
        sub font_first
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
        ld a,(CURY)
        and $18
        or $40
        ld d,a
        ld a,(CURY)
        rrca
        rrca
        rrca
        and $E0
        ld e,a
        ld a,(CURX)
        or e
        ld e,a
        ld b,8
.row:   ld a,(hl)
        ld (de),a
        inc hl
        inc d
        djnz .row
        ld hl,CURX
        inc (hl)
        bit 5,(hl)
        jr z,.done
.newline:
        ld hl,CURX
        ld (hl),0
        inc hl
        inc (hl)
.done:  pop af
        pop bc
        pop de
        pop hl
        ret

t_title: db "VITRINE TEST ROM - ICE FELIX HC",10,10,0
t_ram:  db "RAM ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_low_ram: db "  AT 7000 ",0
t_logic: db 10,"PORT 7E ",0
t_yes:  db "IS THERE",0
t_no:   db "NOT THERE",0
t_half: db 10,"EPROM AT E000 ",0
t_low:  db 10,"RAM FROM 0000 ",0
t_shift: db 10,"RAM MOVED ",0
t_interface: db 10,"INTERFACE RAM ",0
t_timer: db 10,"DRIVE TIMER ",0
t_fdc:  db 10,"CONTROLLER ",0
t_done: db 10,"DONE",10,0

        include "../common/z80_print.asm"
        include "../common/font.asm"

        org $2000
        db MARK0

; the CP/M half: at $E000 when it is seen
        org $6000
        db MARK1

; the interface's, at $0000 when it is seen: 1K of RAM at $2800, seen again at $3800
        org $8008
        jp $0100
        org $8100
        push hl
        push bc
        ld hl,$2800
        ld b,2                  ; the verdict to come: a fault
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $2C
        jr nz,.fill
        ld hl,$3800
.check: ld a,l
        xor h
        xor $10                 ; it was written at $2800
        cp (hl)
        jr nz,.out
        inc hl
        ld a,h
        cp $3C
        jr nz,.check
        ld b,1
.out:   ld a,b
        pop bc
        pop hl
        jp $0700
        org $8700
        ret
