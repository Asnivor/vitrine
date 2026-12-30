; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sorcerers, 4K: in two halves. It finds and tests the RAM, that of the screen and that of the
; characters; shows the ROM's characters and, in reverse, the RAM's; counts loops in a field; looks at the UART, the ROM-PAC and
; the disk system with its two controllers; plays the parallel port as a converter; and shows every key.
        cpu z80
UART    equ $FC
STATUS  equ $FD
LINE    equ $FE
SOUND   equ $FF
FIELD_PORT equ LINE
FIELD_BIT equ $20
PAC     equ $C000
BOOT    equ $BC00
MICROPOLIS equ $BE00
WD      equ $28
WDSELECT equ $2C
VARS    equ $0100
HELD    equ VARS+32
REPORT  equ $0200
STACK   equ $0800
SCREEN  equ $F080
PITCH   equ 64
COLUMNS equ 64
ROWS    equ 30
LINES   equ 16
ROMCHARS equ $F800
RAMCHARS equ $FC00

        org $E000
        di
        jp begin                ; from 0000, where the ROM is until it is read up here
begin:  ld a,($E000)
        ld hl,$4000             ; where does the RAM end?
.size:  ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        jr nz,.sized
        ld a,h
        add a,4
        ld h,a
        cp $C0
        jr nz,.size
.sized: ld a,h
        exx
        ld d,a
        exx
        ld c,h
        ld d,0
        ld ix,.screen
        jp ram_test
.screen:
        ld a,e
        exx
        ld e,a
        exx
        ld d,$F0
        ld c,$08
        ld ix,.chars
        jp ram_test
.chars: ld a,e
        exx
        or e
        ld e,a
        exx
        ld d,$FC
        ld c,$04
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        ld a,e
        exx
        or e
        ld e,a
        push de                 ; the first page without RAM, faults
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,SCREEN
        ld (hl),' '
        ld de,SCREEN+1
        ld bc,PITCH*ROWS-1
        ldir
        ld hl,ROMCHARS
        ld de,RAMCHARS
.char:  ld a,(hl)
        cpl
        ld (de),a
        inc hl
        inc e
        jr nz,.char
        inc d
        jr nz,.char
        ld hl,SCREEN+PITCH*20
        xor a
.shown: ld (hl),a
        inc hl
        inc a
        jr nz,.shown

        ld hl,t_title
        call print
        pop de
        push de
        ld a,d
        call hex
        ld hl,t_pages
        call print
        pop de
        push de
        ld a,e
        or a
        call verdict
        ld hl,t_loops
        call print
        call count_field
        ld hl,t_uart
        call print
        in a,(STATUS)
        call hex
        ld a,$C0                ; the serial line at 1200 baud
        out (LINE),a
        ld a,$55
        out (UART),a
        in a,(STATUS)
        call hex
        ld hl,t_pac
        call print
        ld a,(PAC)
        call hex
        ld hl,t_disk
        call print
        pop de
        ld a,d
        cp $BC
        ld hl,t_none
        jr nz,.nodisk
        ld a,(BOOT)
        cp 'G'
        jr nz,.nodisk
        ld hl,BOOT
        call print
        ld a,(BOOT+$300)
        cp 'G'
        call verdict
        ld a,' '
        call putc
        ld a,$20                ; select drive 0
        ld (MICROPOLIS),a
        ld a,(MICROPOLIS+1)
        call hex
        ld a,(MICROPOLIS)
        call hex
        ld a,' '
        call putc
        ld bc,WDSELECT
        ld a,$04
        out (c),a
        ld bc,WD
        call wd_test
        jr .sound
.nodisk:
        call print
.sound: ld hl,t_sound
        call print
        ld c,30                 ; triangles, each lower than the last
.pitch: ld d,60
.wave:  xor a
.up:    out (SOUND),a
        ld b,c
.hold:  djnz .hold
        add a,32
        jr nz,.up
        dec d
        jr nz,.wave
        ld a,c
        add a,20
        ld c,a
        cp 110
        jr nz,.pitch
        ld hl,t_done
        call print
        jp matrix

readline:
        ld a,c
        out (LINE),a
        in a,(LINE)
        or $E0
        ret
cell:   ld (hl),a
        ret

t_title: db "VITRINE TESTS THE SORCERER",13,"RAM ",0
t_pages: db "00 BYTES ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_uart: db 13,"SERIAL ",0
t_pac:  db 13,"ROM-PAC ",0
t_disk: db 13,"DISK ",0
t_none: db "NONE",0
t_sound: db 13,"SOUND",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_field.asm"
        include "../common/z80_text.asm"
        include "../common/z80_wd.asm"
        include "../common/z80_matrix.asm"
read_line equ readline          ; keys_look isn't used
at_line equ readline
key_wanted equ HELD
KEYLINES equ LINES
