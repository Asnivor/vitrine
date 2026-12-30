; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for VTech's Laser 110, 200, 210 and 310 and the VZ-200: 16K, whose words are in the second chip. It tests the
; memory with what is fitted, shows both colour sets and the graphics, sounds the speaker, asks the disk controller and then
; shows the keys and the joysticks. The words are in ASCII from $7C00 on as well.

        cpu z80
RAM_FIRST equ $78
RAM_END equ 0
LATCH   equ $6800               ; the speaker (bits 0 and 5), the graphics (3) and the colours (4); read, the keys
SCREEN  equ $7000
WORDS   equ $7C00
STACK   equ $7C00
VARS    equ $7E00
CURSOR  equ VARS
TICKS   equ VARS+2

        org 0
        di
        jp start
        ds $38-$,0
        push hl
        ld hl,(TICKS)
        inc hl
        ld (TICKS),hl
        pop hl
        ei
        ret

start:  xor a
        ld (LATCH),a
        inc a
        out ($70),a             ; the 64K module's second bank: its first is the 16K at $8000
        ld hl,SCREEN            ; the picture's 2K; IX has the faults, and what the memory's test finds is in BC
        ld ix,0
.fill:  ld a,h
        xor l
        ld (hl),a
        inc hl
        bit 3,h
        jr z,.fill
        ld hl,SCREEN
.check: ld a,h
        xor l
        cp (hl)
        jr z,.good
        inc ix
.good:  cpl
        ld (hl),a
        cp (hl)
        jr z,.good2
        inc ix
.good2: ld (hl),$60
        inc hl
        bit 3,h
        jr z,.check
        include "../common/ram8080.asm"
begin:  ld sp,STACK
        push bc
        ld hl,WORDS
        ld de,WORDS+1
        ld bc,511
        ld (hl),' '
        ldir

        ld de,0
        ld hl,t_title
        call line
        ld de,64
        ld hl,t_ram
        call line
        pop bc
        push bc
        ld h,b
        ld l,0
        dec hl
        call hex4
        ld a,' '
        call putc
        pop bc
        push bc
        ld a,c
        or a
        call verdict
        ld de,96
        ld hl,t_video
        call line
        push ix
        pop hl
        ld a,h
        or l
        call verdict
        ld hl,t_banks           ; the 64K module's four banks at $C000
        call print
        ld bc,$0470
.mark:  dec b
        out (c),b
        ld a,b
        cpl
        ld ($C000),a
        inc b
        djnz .mark
        ld de,0
        ld b,4
.read:  dec b
        out (c),b
        ld a,($C000)
        cpl
        cp b
        jr nz,.other
        inc e
.other: inc b
        djnz .read
        ld a,e
        call hex
        pop bc

        ld de,128
        ld hl,t_loops
        call line
        ld hl,0
        ld (TICKS),hl
        im 1
        ei
        ld a,1
        call wait
        ld a,(TICKS)
        ld b,a
        ld hl,0
.count: inc hl
        ld a,(TICKS)
        cp b
        jr z,.count
        call hex4
        ld hl,t_disk            ; the disk controller's polling and write protection, and its ROM
        call print
        in a,($12)
        call hex
        in a,($13)
        call hex
        ld a,($4000)
        call hex

        ld hl,SCREEN+$180       ; every block and colour, and the first letters inverse
.blocks: ld a,l
        ld (hl),a
        inc l
        jr nz,.blocks
        ld a,$10
        ld (LATCH),a
        ld a,30
        call wait
        ld a,$08
        ld (LATCH),a
        ld a,30
        call wait
        ld a,$18
        ld (LATCH),a
        ld a,30
        call wait
        xor a
        ld (LATCH),a

        ld de,160
        ld hl,t_sound
        call line
        ld c,160
.tone:  ld hl,150
.wave:  ld a,1
        ld (LATCH),a
        ld b,c
.high:  djnz .high
        ld a,$20
        ld (LATCH),a
        ld b,c
.low:   djnz .low
        dec hl
        ld a,h
        or l
        jr nz,.wave
        ld a,c
        sub 40
        ld c,a
        jr nz,.tone
        ld (LATCH),a
        ld hl,t_done
        call print
        ld de,224
        ld hl,t_ready
        call line

keys:   ld de,256
        ld hl,t_keys
        call line
        ld hl,LATCH+$FE
.row:   ld a,(hl)
        and $3F
        call hex
        rlc l
        ld a,l
        cp $FE
        jr nz,.row
        ld de,288
        ld hl,t_sticks
        call line
        in a,($2E)
        call hex
        in a,($2D)
        call hex
        in a,($2B)
        call hex
        in a,($27)
        call hex
        jr keys

; A fiftieths of a second
wait:   push bc
        ld b,a
.next:  ld a,(TICKS)
        ld c,a
.same:  ld a,(TICKS)
        cp c
        jr z,.same
        djnz .next
        pop bc
        ret

; HL's text at DE, from the screen's start
line:   push hl
        ld hl,SCREEN
        add hl,de
        ld (CURSOR),hl
        pop hl
        jp print
putc:   push hl
        push de
        ld hl,(CURSOR)
        ld de,WORDS-SCREEN
        push af
        and $3F
        or $40
        ld (hl),a
        pop af
        inc hl
        ld (CURSOR),hl
        dec hl
        add hl,de
        ld (hl),a
        pop de
        pop hl
        ret
        include "../common/text8080.asm"

        org $2000
t_title: db "VITRINE TESTS THE LASER AND VZ",0
t_ram:  db "RAM 7800 TO ",0
t_video: db "VIDEO RAM ",0
t_banks: db " BANKS ",0
t_loops: db "LOOPS ",0
t_disk: db " DISK ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS   ",0
t_sticks: db "STICKS ",0
