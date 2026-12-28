; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A program of our own in place of the console's, for both Neo Geo Pockets: the processor's sums, blocks and calls, a
; channel's transfers, the timers against the lines, the Z80 with its mailbox and interrupts, a cartridge's flash, the
; clock, two planes and a chain of sprites over stripes, four voices, the power button and every key.
; python tools/testrom/asm.py tests/roms/ngp/ngp.asm tests/roms/ngp/ngp.rom --size 0x10000

        cpu tlcs900
        org $FF0000

FRAMES equ $4000                        ; words that the interrupts count
STRIPES equ $4002
FAULTS equ $4004
CALLS equ $4006                         ; from the Z80
SWIS equ $4008
POWERS equ $400A
MOVED equ $400C
SEEN equ $400E                          ; the keys that have been pressed
TOLD equ $4010                          ; what the loop has said: 1 the clock, 2 the power button, 4 the keys
SPARE equ $4100
LOG equ $5000                           ; the text again
MAP equ $9000                           ; the first plane, 64 bytes a line
CARTRIDGE equ $200000

start:
        di
        ld ($80), 0                     ; as fast as it goes
        ld xsp, $6C00
        ld xhl, $4000
        ld xde, $4001
        ld bc, $2BFF
        ld (xhl), 0
        ldir
        ld xhl, $8800
        ld xde, $8801
        ld bc, $37FF
        ld (xhl), 0
        ldir
        ld xiy, LOG

; ---- the picture ----
        ld ($8002), 0
        ld ($8003), 0
        ld ($8004), 160
        ld ($8005), 148
        ld ($8012), 5                   ; the frame, four lines of it
        ld ($8118), $80
        ld ($810B), 7                   ; the greys of the first plane, the second and the sprites
        ld ($8113), 3
        ld ($8103), 5
        ld xhl, colours
        ld xde, $8280                   ; from the first plane's
        ld bc, 8
        ldirw
        ld xde, $8300                   ; the second's
        ld bc, 8
        ldirw
        ld xde, $8200                   ; the sprites'
        ld bc, 8
        ldirw
        ld xde, $83E0                   ; the background's and the frame's
        ld bc, 16
        ldirw
        ld xhl, letters
        ld xde, $A000+32*16
        ld ix, 64*8
.letter:
        ld c, (xhl+)
        ld wa, 0
        ld b, 8
.dot:   sla 2, wa                       ; the leftmost dot ends up highest
        rlc 1, c
        jr nc, .paper
        or a, 3
.paper: djnz b, .dot
        ld (xde+), wa
        djnz ix, .letter
        ld xhl, shapes
        ld xde, $A000+16
        ld bc, 16
        ldirw

        ld xhl, title
        ld xde, MAP+64+2
        call print
        ld xhl, $9800+64*10             ; a few of the second plane's
        ld b, 32*4
.second: ldw (xhl+), 1
        djnz b, .second
        ld ($8034), 3
        ld xhl, chain
        ld xde, $8800
        ld bc, 16
        ldir

; ---- the processor ----
        ld a, $7F
        add a, 1
        push f
        pop c
        cp c, $94                       ; negative, too large, a half carry
        call nz, fault
        ld wa, 1000
        ld c, 7
        div wa, c
        cp wa, $068E
        call nz, fault
        ld xwa, -100
        ld bc, 7
        divs xwa, bc
        cp xwa, $FFFEFFF2
        call nz, fault
        ld wa, -3
        ld bc, 1000
        muls xwa, bc
        cp xwa, $FFFFF448
        call nz, fault
        ld a, $38
        add a, $45
        daa a
        cp a, $83
        call nz, fault
        ldf 0
        ld a, 5
        incf
        ld a, 9
        ld c, ra0
        cp c, 5
        call nz, fault
        ldf 0
        ld bc, $405C
        minc4 32, bc
        cp bc, $4040
        call nz, fault
        ld wa, $1234
        mirr wa
        cp wa, $2C48
        call nz, fault
        ld bc, $0840
        bs1f a, bc
        cp a, 6
        call nz, fault
        ld xwa, $12345678
        ld bc, qwa
        cp bc, $1234
        call nz, fault
        ld xiz, $1234
        link xiz, -8
        ld (xiz-4), $77
        cp (xsp+4), $77
        call nz, fault
        unlk xiz
        cp xiz, $1234
        call nz, fault
        swi 3
        cpw (SWIS), 1
        call nz, fault
        ld xhl, title
        ld bc, 20
        ld a, 'O'                       ; the third letter
        cpir a, (xhl)
        cp bc, 17
        call nz, fault
        ld xde, MAP+64*3+2
        ld xhl, sums_good
        ld xix, sums_bad
        call verdict

; ---- the interrupts ----
        ld xwa, title                   ; the first channel: 16 bytes, one with every beat of the first timer
        ldc dmas0, xwa
        ld xwa, SPARE
        ldc dmad0, xwa
        ld wa, 16
        ldc dmac0, wa
        ld a, 0                         ; to a place that goes up
        ldc dmam0, a
        ld ($7C), $10
        ld ($79), 5                     ; the channel's end
        ld ($73), 3                     ; the first timer
        ld ($71), $34                   ; the picture's end, the Z80's call
        ld ($22), 2
        ld ($24), 1                     ; every 128 clocks
        ld ($38), $30                   ; the picture's end comes when its pin falls
        ld ($20), $81
        ei 0
        ld xhl, 0
.moving:
        cpw (MOVED), 0
        jr nz, .moved
        inc 1, xhl
        cp xhl, 20000
        jr lt, .moving
        call fault
.moved: ld xhl, title                   ; the channel went up at the target only
        ld a, (xhl)
        ld xhl, SPARE
        ld b, 16
.compare:
        cp a, (xhl+)
        call nz, fault
        djnz b, .compare
        ld xde, MAP+64*4+2
        ld xhl, channel_good
        ld xix, channel_bad
        call verdict

        ld ($20), 0
        ld ($22), 10                    ; now every ten lines
        ld ($24), 0
        ld ($20), $81
        call frame
        ldw (STRIPES), 0
        ld b, 10
.wait:  call frame
        djnz b, .wait
        ld wa, (STRIPES)
        sub wa, 151                     ; 152 lines count in a picture
        cp wa, 3
        call nc, fault
        ld xde, MAP+64*5+2
        ld xhl, lines_good
        ld xix, lines_bad
        call verdict

; ---- the Z80 ----
        ld ($B9), $AA
        ld xhl, z80_code
        ld xde, $7000
        ld bc, z80_end-z80_code
        ldir
        ld ($BC), 0
        ld ($B9), $55
        ld ($27), 100                   ; the fourth timer beats for it
        ld ($28), $04
        ld ($2D), $0C
        ld ($25), $BF
        ld ($20), $89
        call frame
        ld ($BC), $5A
        ld ($BA), 1                     ; and once what it can't refuse
        call frame
        call frame
        cp ($BC), $A5
        call nz, fault
        cpw (CALLS), 1
        call nz, fault
        cp ($7E01), 1
        call nz, fault
        cp ($7E00), 5
        call c, fault
        ld xde, MAP+64*6+2
        ld xhl, z80_good
        ld xix, z80_bad
        call verdict

; ---- a cartridge ----
        ld ($3C), $20
        ld ($3D), $FF
        ld ($68), $13
        cp (CARTRIDGE), 'C'
        jrl nz, .without
        ld a, $90
        call command
        cp (CARTRIDGE), $98
        call nz, fault
        cp (CARTRIDGE+1), $AB
        call nz, fault
        ld (CARTRIDGE), $F0
        ld a, $80                       ; the last sector away
        call command
        ld (CARTRIDGE+$5555), $AA
        ld (CARTRIDGE+$2AAA), $55
        ld (CARTRIDGE+$7C000), $30
.busy:  cp (CARTRIDGE+$7C000), $FF
        jr nz, .busy
        ld a, $A0
        call command
        ld (CARTRIDGE+$7C003), $5A
        ld a, $A0
        call command
        ld (CARTRIDGE+$7C003), $F0
        cp (CARTRIDGE+$7C003), $50
        call nz, fault
        cp (CARTRIDGE+$7C004), $FF
        call nz, fault
        ld xde, MAP+64*7+2
        ld xhl, flash_good
        ld xix, flash_bad
        call verdict
        jr .sound
.without:
        ld xhl, no_flash
        ld xde, MAP+64*7+2
        call print

; ---- four voices, two on each side ----
.sound: ld ($B8), $55
        ld ($A1), $8E                   ; the left one: 440 and 550 hertz
        ld ($A1), $0D
        ld ($A1), $92
        ld ($A1), $AF
        ld ($A1), $0A
        ld ($A1), $B4
        ld ($A0), $E5                   ; the right one: noise
        ld ($A0), $F8
        ld ($A0), $B6
        ld ($B3), 4                     ; the power button may call
        ld ($90), 1                     ; the clock runs
        ld a, ($96)
        ld (SPARE+32), a

; ---- the clock, the button and the keys ----
loop:   call frame
        ld a, ($8802)
        inc 1, a
        ld ($8802), a
        ld a, ($B0)
        or (SEEN), a
        ld c, a
        ld xhl, names
        ld xde, MAP+64*16+4
        ld b, 7
.key:   ld a, (xhl+)
        rrc 1, c
        jr c, .down
        ld a, '-'
.down:  ld (xde+), a
        inc 1, xde
        djnz b, .key
        bit 0, (TOLD)
        jr nz, .power
        ld a, ($96)
        cp a, (SPARE+32)
        jr z, .power
        set 0, (TOLD)
        ld xhl, clock_good
        ld xde, MAP+64*8+2
        call print
.power: bit 1, (TOLD)
        jr nz, .keys
        cpw (POWERS), 0
        jr z, .keys
        set 1, (TOLD)
        ld xhl, power_good
        ld xde, MAP+64*9+2
        call print
.keys:  bit 2, (TOLD)
        jr nz, loop
        cp (SEEN), $7F
        jrl nz, loop
        set 2, (TOLD)
        ld xhl, keys_good
        ld xde, MAP+64*17+2
        call print
        jrl loop

; ---- routines ----
frame:  push wa
        ld wa, (FRAMES)
.still: halt
        cp wa, (FRAMES)
        jr z, .still
        pop wa
        ret

fault:  incw 1, (FAULTS)
        ret

; XHL if nothing has failed since the last time, or XIX.
verdict:
        cpw (FAULTS), 0
        jr z, print
        ldw (FAULTS), 0
        ld xhl, xix
print:  ld a, (xhl+)                    ; from XHL to the map at XDE, and into the log
        ld (xiy+), a
        cp a, 0
        ret z
        ld (xde+), a
        ld (xde+), 0
        jr print

command:
        ld (CARTRIDGE+$5555), $AA
        ld (CARTRIDGE+$2AAA), $55
        ld (CARTRIDGE+$5555), a
        ret

on_frame:
        incw 1, (FRAMES)
        reti
on_stripe:
        push wa
        incw 1, (STRIPES)
        ld wa, (STRIPES)
        and a, 3
        or a, $80
        ld ($8118), a
        pop wa
        reti
on_call:
        incw 1, (CALLS)
        reti
on_software:
        incw 1, (SWIS)
        reti
on_power:
        incw 1, (POWERS)
        reti
on_moved:
        incw 1, (MOVED)
        reti
on_other:
        incw 1, (FAULTS)
        reti

; ---- the Z80's program, from its address 0 ----
        cpu z80
z80_code:
        ld sp,$0F00
        im 1
        ei
.ask:   ld a,($8000)
        cp $5A
        jr nz,.ask
        ld a,$A5
        ld ($8000),a
        ld ($C000),a
.done:  jr .done
        ds z80_code+$38-$
        push af                         ; the timer's beat
        ld a,($0E00)
        inc a
        ld ($0E00),a
        out ($FF),a
        pop af
        ei
        reti
        ds z80_code+$66-$
        push af
        ld a,($0E01)
        inc a
        ld ($0E01),a
        pop af
        retn
z80_end:
        cpu tlcs900

; ---- data ----
colours:
        dw $FFF, $F00, $0F0, $FFF       ; the first plane's: white letters
        dw $FFF, $F00, $0F0, $FFF
        dw $000, $080, $0A0, $5A0       ; the second's
        dw $000, $080, $0A0, $5A0
        dw $000, $00F, $0FF, $08F       ; the sprites'
        dw $000, $00F, $0FF, $08F
        dw $200, $400, $600, $800, $A00, $C00, $E00, $F00
        dw $000, $111, $222, $333, $444, $00A, $666, $777
shapes: dw $FFFF, $C003, $C003, $C003, $C003, $C003, $C003, $FFFF
        dw $03C0, $0FF0, $3FFC, $FFFF, $FFFF, $3FFC, $0FF0, $03C0
chain:  db 2, $18, 20, 104              ; each hangs on the one before
        db 2, $1C, 10, 104
        db 2, $1E, 10, 4
        db 2, $1E, 10, 4
names:  db "UDLRABO"
title:  db "NEO GEO POCKET TEST", 0
sums_good: db "PROCESSOR OK", 0
sums_bad: db "PROCESSOR FAILS", 0
channel_good: db "CHANNEL OK", 0
channel_bad: db "CHANNEL FAILS", 0
lines_good: db "LINES OK", 0
lines_bad: db "LINES FAIL", 0
z80_good: db "Z80 OK", 0
z80_bad: db "Z80 FAILS", 0
flash_good: db "FLASH OK", 0
flash_bad: db "FLASH FAILS", 0
no_flash: db "NO CARTRIDGE", 0
clock_good: db "CLOCK OK", 0
power_good: db "POWER OK", 0
keys_good: db "KEYS OK", 0
letters:
        include "../common/font.asm"

        org $FFFE00                     ; where the console starts after it has been on
        long start
        org $FFFF00
        long start, on_other, on_other, on_software, on_other, on_other, on_other, on_other
        long on_power, on_other, on_other, on_frame, on_call, on_other, on_other, on_other
        long on_stripe, on_other, on_other, on_other, on_other, on_other, on_other, on_other
        long on_other, on_other, on_other, on_other, on_other, on_moved, on_other, on_other, on_other
