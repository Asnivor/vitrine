; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the CCE MC-1000 and the GEM 1000: 16K in the place of both of its ROMs. It draws what it
; finds:
;   the RAM, 16K or 48K, tested without using any of it, and the video RAM that stands over the last 16K of it
;   every mode of the MC6847
;   the AY-3-8910's registers, and its tones, noise and envelope
;   how often a loop goes round between two interrupts, which here come from a timer of their own
;   the keyboard's eight lines, then SHIFT and CTRL, bit 0 to 7, 1 = pressed, each kept once it has been seen
        cpu z80
VARS    equ $3000
REPORT  equ $3100
STACK   equ $2FF0
KEYLINES equ 9                  ; SHIFT and CTRL are the last
AYPORTS equ $40                 ; port A out, B in
FIELD   equ 6                   ; ticks: they come 368 times a second

VIDEO   equ $8000
MODE    equ $80                 ; bit 0: the video RAM out

        org $C000               ; and at $0000 until the CPU comes here
        jp start

start:
        di
        im 1
        xor a
        out (MODE),a
        ld d,$00
        ld c,$40
        ld ix,.first
        jp ram_test
.first: ld a,e
        ex af,af'
        ld a,1                  ; the expansion's RAM, under the video RAM too
        out (MODE),a
        ld hl,$4000
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        ld e,2                  ; bit 1: there is none
        jr nz,.second
        ld d,$40
        ld c,$80
        ld ix,.second
        jp ram_test
.second:
        ld a,e
        ld sp,STACK
        push af
        ld a,$5A                ; in the RAM that the video RAM hides, or nowhere
        ld (VIDEO),a
        xor a
        out (MODE),a
        ld d,VIDEO/256
        ld c,$18
        ld ix,.video
        jp ram_test
.video: ld a,e
        push af
        ld a,$C3                ; the interrupt's routine
        ld ($0038),a
        ld hl,tick
        ld ($0039),hl
        ld hl,REPORT
        ld (RPTR),hl
        ei

; ---- the MC6847's modes ----
        ld hl,VIDEO             ; the bytes of the addresses, mixed
.fill:  ld a,h
        rlca
        rlca
        rlca
        xor l
        ld (hl),a
        inc hl
        ld a,h
        cp (VIDEO+$1800)/256
        jr nz,.fill
        ld d,$00                ; text; $20 the program's patterns, $40 semigraphics, $60 six rows of them
.texts: ld a,d
        call show
        ld a,d
        add a,$20
        ld d,a
        cp $80
        jr nz,.texts
.modes: ld a,d                  ; the mode is in bits 2 to 4, the colours in bit 1
        call show
        inc d
        inc d
        ld a,d
        cp $A0
        jr nz,.modes

; ---- the results ----
        xor a
        out (MODE),a
        ld hl,VIDEO
        ld (CURSOR),hl
.clear: ld (hl),$20
        inc hl
        ld a,h
        cp (VIDEO+$200)/256
        jr nz,.clear
        ld hl,t_title
        call print
        ld hl,t_ram
        call print
        ex af,af'
        or a
        call verdict
        ld hl,t_expansion
        call print
        pop bc                  ; B = the video RAM's, C = the flags, of no use
        pop de                  ; D = the expansion's
        push bc
        bit 1,d
        ld hl,t_none
        jr nz,.none
        bit 0,d
        call verdict
        ld a,1                  ; what was written under the video RAM is still there
        out (MODE),a
        ld a,(VIDEO)
        ld d,a
        xor a
        out (MODE),a
        ld hl,t_under
        call print
        ld a,d
        cp $5A
        call verdict
        jr .there
.none:  call print
.there: ld hl,t_video
        call print
        pop bc
        bit 0,b
        call verdict
        ld hl,t_ay
        call print
        call ay_check
        call verdict
        ld hl,t_loops
        call print
        call count_loops
        ld hl,VIDEO+15*32       ; the 64 characters, half of them inverse
        ld a,$10
.all:   ld (hl),a
        inc a
        inc hl
        bit 5,l
        jr nz,.all
        ld hl,ay_song
        call ay_play
keys:   halt
        call keys_look
        jr keys

show:   out (MODE),a            ; A's mode for three fields
        ld b,3*FIELD
        jp wait

; ---- what the common parts want ----
putscr: push hl
        ld hl,(CURSOR)
        cp 13
        jr z,.line
        and $3F
        ld (hl),a
        inc hl
.done:  ld (CURSOR),hl
        pop hl
        ret
.line:  ld a,l
        and $E0
        add a,32
        ld l,a
        jr nc,.done
        inc h
        jr .done

at_line:                        ; from line 8 on, two a line
        ld a,c
        and $FE
        rlca
        rlca
        rlca
        rlca
        ld l,a
        ld h,(VIDEO+$100)/256
        bit 0,c
        jr z,.left
        ld a,l
        or 12
        ld l,a
.left:  ld (CURSOR),hl
        ret

read_line:                      ; a nought in the AY's port A for the line; its keys are bits 0 to 5 of port B
        push bc
        push de
        ld a,c
        cp 8
        jr z,.shifts
        ld b,c
        inc b
        ld a,$7F
.shift: rlca
        djnz .shift
        ld e,14
        call ay_write
        inc e
        call ay_read
        cpl
        and $3F
        jr .done
.shifts: ld e,15
        call ay_read
        cpl
        and $C0
.done:  pop de
        pop bc
        ret

ay_write:
        push af
        ld a,e
        out ($20),a
        pop af
        out ($60),a
        ret
ay_read:
        ld a,e
        out ($20),a
        in a,($40)
        ret

        include "../common/z80_ram_test.asm"
        include "../common/z80_tick.asm"
        include "../common/z80_report.asm"
        include "../common/z80_wait.asm"
        include "../common/z80_ay.asm"

key_wanted: db $3F,$3F,$3F,$3F,$3F,$3F,$3F,$3F,$C0

t_title: db "VITRINE TEST ROM - MC-1000",13,0
t_ram:  db "RAM 16K ",0
t_expansion: db 13,"EXPANSION 32K ",0
t_none: db "NOT THERE",0
t_under: db 13,"RAM UNDER VIDEO ",0
t_video: db 13,"VIDEO RAM ",0
t_ay:   db 13,"AY REGISTERS ",0
t_loops: db 13,"LOOPS A TICK ",0
