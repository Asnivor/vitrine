; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Coleco ADAM: the first 8K of the three that its start-up program has. It tests the 64K
; and the expansion's, looks at every ROM, tests the picture's memory and shows its colours, sprites and modes, and counts
; its interrupts, which are the processor's NMI. Then it lets the network's master go (master.asm), which asks the keyboard,
; the tapes, both disk drives and the printer, each with a program of ours; starts them all again by the reset line; plays the
; sound chip; and shows every key, stick and keypad.
        cpu z80
NET     equ $20                 ; bit 0 falling starts the network again, bit 1 chooses half of the last ROM
SWITCH  equ $60                 ; bits 0 and 1 the lower half, 2 and 3 the upper
KEYPAD  equ $80
VIDEO   equ $A0
VIDEOC  equ $A1
STICK   equ $C0
SOUND   equ $E0
PLAYER1 equ $FC
PLAYER2 equ $FE
VARS    equ $8000
FITTED  equ VARS+12
REPORT  equ $8050
MOVED   equ $8800
STACK   equ $8F00
MAIL    equ $9000               ; where the master looks and writes
SPOT    equ $BFF0
KEYROW  equ 14
KEYLINES equ 19                 ; thirteen, the sticks, and two for each keypad

        org 0
        di
        jp start
        org $0066
        jp vdp_tick

start:  xor a
        out (SWITCH),a
        ld d,$80
        ld c,$80
        ld ix,.upper
        jp ram_test
.upper: ld b,e                  ; the expansion's upper half, if it's there
        ld a,8
        out (SWITCH),a
        ld hl,SPOT
        ld (hl),$A6
        ld a,(hl)
        cp $A6
        ld c,0
        jr nz,.none
        exx
        ld d,$80
        ld c,$80
        ld ix,.expansion
        jp ram_test
.expansion:
        ld a,e
        exx
        inc c
        or a
        jr z,.none
        inc c
.none:  xor a
        out (SWITCH),a
        ld a,(SPOT)             ; the machine's own is another
        or a
        jr z,.own
        ld b,1
.own:   ld sp,STACK
        push bc
        ld hl,moved
        ld de,MOVED
        ld bc,moved_end-moved
        ldir
        ld a,1                  ; both lower halves, from up there
        ld ix,MOVED+moved_back-moved
        jp MOVED
low_done:
        pop bc
        ld a,b
        or e
        push af
        ld a,c
        or a
        jr z,no_card
        push bc
        ld a,2
        ld (FITTED),a
        ld ix,MOVED+moved_back2-moved
        jp MOVED
low_done2:
        pop bc
        ld a,c
        dec a
        or e
        inc a
        ld c,a
no_card:
        push bc                 ; C: 0 no expansion, 1 good, else a fault
        ld hl,REPORT
        ld (RPTR),hl
        call sn_quiet
        call vdp_memory
        push af
        call vdp_screen
        ld hl,t_title
        call print
        pop de
        pop bc
        pop af
        push de
        push bc
        call verdict
        ld hl,t_card
        call print
        pop bc
        ld a,c
        or a
        ld hl,t_none
        jr z,.said
        dec a
        ld hl,t_good
        jr z,.said
        ld hl,t_fault
.said:  call print
        call roms
        ld hl,t_video
        call print
        pop af
        call verdict
        call vdp_modes
        ld hl,t_loops
        call print
        call vdp_loops
        ld hl,t_interrupts
        call print
        call vdp_interrupts
        call network
        ld hl,t_sound
        call print
        call sn_play
        ld hl,t_done
        call print
.keys:  call vdp_frame
        call keys_look
        jr .keys

; Run from the upper half: tests the lower one that A chooses, and gives our ROM back.
moved:  out (SWITCH),a
        ld d,0
        ld c,$80
        include "../common/z80_ram_test.asm"
moved_back:
        xor a
        out (SWITCH),a
        jp low_done
moved_back2:
        xor a
        out (SWITCH),a
        jp low_done2
moved_os7:                      ; the ends of the other machine's ROM to HL
        ld a,3
        out (SWITCH),a
        ld hl,($0000)
        ld a,($1FFF)
        ld h,a
        xor a
        out (SWITCH),a
        ret
moved_end:

; what each ROM begins with, and whether it ends with the opposite
roms:   ld hl,t_roms
        call print
        ld e,0
        ld hl,($2000)
        ld a,($3FFF)
        call .one
        ld hl,($4000)
        ld a,($5FFF)
        call .one
        ld hl,($6000)
        ld a,($7FFF)
        call .one
        ld a,2
        out (NET),a
        ld hl,($6000)
        ld a,($7FFF)
        push af
        xor a
        out (NET),a
        pop af
        call .one
        call MOVED+moved_os7-moved
        ld a,h
        call .one
        ld a,e
        or a
        jp verdict
.one:   cpl
        cp l
        jr z,.good
        inc e
.good:  ld a,l
        push de
        call hex
        ld a,' '
        call putc
        pop de
        ret

network:
        ld hl,t_network
        call print
        ld hl,t_word
        ld de,MAIL
        ld bc,16
        ldir
        ld b,40
        call vdp_wait
        ld a,(MAIL+4)
        call hex
        ld a,' '
        call putc
        ld a,(MAIL+5)           ; none lost, and what we wrote is there twice
        ld c,a
        ld hl,MAIL+8
        ld de,MAIL+16
        ld b,8
.same:  ld a,(de)
        cp (hl)
        jr z,.next
        inc c
.next:  inc hl
        inc de
        djnz .same
        ld a,c
        or a
        call verdict
        ld a,1
        out (NET),a
        xor a
        out (NET),a
        ld b,60
        call vdp_wait
        ld hl,t_again
        call print
        ld hl,.answers
        ld b,5
.reset: push bc
        ld e,(hl)
        inc hl
        ld d,hi(MAIL)
        ld a,(de)
        push hl
        call hex
        pop hl
        pop bc
        djnz .reset
        ld hl,t_tape
        ld de,MAIL+$31
        ld b,2
        call .show
        ld hl,t_disks
        ld de,MAIL+$41
        ld b,4
        call .show
        ld hl,t_space
        ld de,MAIL+$49
        ld b,4
        call .show
        ld hl,t_printer
        ld de,MAIL+$51
        ld b,3
.show:  push bc
        push de
        call print
        pop hl
        pop bc
.byte:  ld a,(hl)
        inc hl
        push hl
        push bc
        call hex
        pop bc
        pop hl
        djnz .byte
        ret
.answers: db $20,$30,$40,$48,$50

read_line:                      ; line C: the keyboard's rows, both sticks, then a bit for each number of a keypad
        push hl
        push de
        ld a,c
        sub 13
        jr nc,.pads
        ld hl,MAIL+$21
        ld b,0
        add hl,bc
        ld a,(hl)
.out:   pop de
        pop hl
        ret
.pads:  cp 2
        jr nc,.keypad
        ld d,c
        ld c,PLAYER1
        or a
        jr z,.first
        ld c,PLAYER2
.first: out (STICK),a
        in a,(c)
        cpl
        and $4F
        ld e,a
        out (KEYPAD),a
        in a,(c)
        ld c,d
        bit 6,a
        ld a,e
        jr nz,.out
        or $20                  ; the second button
        jr .out
.keypad: sub 2
        ld d,a
        out (KEYPAD),a
        cp 2
        in a,(PLAYER1)
        jr c,.number
        in a,(PLAYER2)
.number: and 15
        ld e,a
        cp 15
        ld a,0
        jr z,.out
        ld a,e
        rrca
        rrca
        rrca
        xor d                   ; the half asked for?
        and 1
        ld a,0
        jr nz,.out
        ld a,e
        and 7
        ld b,a
        inc b
        ld a,$80
.shift: rlca
        djnz .shift
        jr .out

key_wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$F3,$FF,1,1,1,1, $6F,$6F, $EE,$7E,$EE,$7E

pause:  ld b,8
        jp vdp_wait
sn_write:
        out (SOUND),a
        ret

t_title: db "VITRINE TEST ROM - ADAM",13,13,"RAM ",0
t_card: db ", EXPANSION ",0
t_none: db "NONE",0
t_roms: db 13,"ROMS ",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_interrupts: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_network: db 13,"NETWORK ",0
t_again: db 13,"STARTED AGAIN ",0
t_tape: db 13,"TAPES ",0
t_disks: db 13,"DISKS ",0
t_space: db " ",0
t_printer: db 13,"PRINTER ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",13,0
t_word: db "NET!",0,0,0,0,"THIS ONE"

        include "../common/z80_report.asm"
        include "../common/z80_vdp_ports.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_sn76489.asm"
        include "../common/font.asm"
