; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Profi: 64K, its four pages with the halves as half of the EPROMs have them (the 128's
; editor, BASIC, the system, TR-DOS), each with a mark of its own. The machine starts in the system's page, which only
; goes to the editor's, where the program is. It writes what it finds on the screen and, as characters, in RAM at LOG:
;   the RAM; the loops from one interrupt to the next, and with the wide picture, for which the processor is slower; the
;   four pages of the ROM; the 64 pages of RAM at $C000; the chosen page at $4000 with page 7 at $C000; page 6 at $8000;
;   page 0 at $0000 for the ROM, and the lock, which it frees; the disk controller's track register, by each set of
;   ports that reaches it; and the clock's year.
; Then each press of keys, as the half-rows (in bits 0-7) and the lines (0-5) that go low. The space bar ends that with
; the wide picture: every colour as ink and paper, and a palette.
        cpu z80
LOG     equ $B800               ; everything printed
VARS    equ $BE00
FRAMES  equ VARS                ; frame interrupts so far
CURX    equ VARS+2
CURY    equ VARS+3
LOGP    equ VARS+4
SPARE   equ VARS+6
LAST    equ VARS+8              ; the keys that were down, as printed
STACK   equ VARS
HIGH    equ $9000               ; code that runs in RAM
LOW     equ $7000               ; the same while &8000 has another page
MARK    equ $3FF0               ; in each page of the ROM

        org $0000
        di
        jp begin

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
        include "../common/zx48_start.asm"
        ld hl,ramcode
        ld de,HIGH
        ld bc,ramcode_end-ramcode
        ldir
        ld hl,lowcode
        ld de,LOW
        ld bc,lowcode_end-lowcode
        ldir

        ld hl,t_loops
        call print
        ei
        call HIGH+count_code-ramcode
        call hexword
        ld hl,t_wide
        call print
        call HIGH+wide_loops-ramcode
        call hexword
        di

        ld hl,t_pages
        call print
        call HIGH+rom_marks-ramcode
        push de
        call hexword
        ld a,' '
        call putc
        pop hl
        call hexword
        ld hl,t_ram1m
        call print
        call HIGH+megabyte-ramcode
        call verdict
        ld hl,t_window
        call print
        call HIGH+window-ramcode
        call verdict
        ld hl,t_six
        call print
        call LOW
        call verdict
        ld hl,t_low
        call print
        call HIGH+lowram-ramcode
        call verdict
        ld hl,t_disk
        call print
        call HIGH+disk-ramcode
        push de
        call hexword
        ld a,' '
        call putc
        pop hl
        call hexword
        ld hl,t_clock
        call print
        call HIGH+year-ramcode
        call hex

; ---- the keys ----
        ld hl,t_keys
        call print
        ei
keys:   halt
        call pressed
        ld hl,(LAST)
        or a
        sbc hl,de
        jr z,keys
        ld (LAST),de
        ld a,d
        or e
        jr z,keys               ; let go
        push de
        ex de,hl
        call hexword
        ld a,' '
        call putc
        pop de
        ld a,d
        cp $80
        jr nz,keys
        dec e
        jr nz,keys
        di                      ; the space bar
        jp HIGH+wide_picture-ramcode

; D: the half-rows with a line of the first five low; E: those lines and the sixth
pressed:
        ld de,0
        ld bc,$FEFE
.row:   in a,(c)
        cpl
        and $3F
        ld h,a
        or e
        ld e,a
        ld a,h
        and $1F
        jr z,.next
        ld a,b
        cpl
        or d
        ld d,a
.next:  rlc b
        jr c,.row
        ret

; ---- what runs from RAM: nothing in it calls the ROM ----
ramcode:
        include "../common/zx48_count.asm"

; Port $7FFD = A, port $DFFD = E.
ports:  push bc
        ld bc,$7FFD
        out (c),a
        ld b,$DF
        out (c),e
        pop bc
        ret

; B is A, and everything as it was
back:   ld b,a
        xor a
        ld e,a
        call HIGH+ports-ramcode
        ld a,b
        ret

wide_loops:
        xor a
        ld e,$80
        call HIGH+ports-ramcode
        call HIGH+count_code-ramcode
        xor a
        ld e,a
        jr ports

; HL, DE: the marks of the system's page, TR-DOS's, the editor's and BASIC's
rom_marks:
        ld a,$10
        ld e,0
        call HIGH+ports-ramcode
        call $3D10
        ld h,a
        ld a,$10
        call HIGH+ports-ramcode
        call $3D00
        ld l,a
        ld a,(MARK)
        ld c,a
        call HIGH+back-ramcode
        ld a,(MARK)
        ld d,a
        ld e,c
        ret

; Page C of the 64 at $C000 (or at $4000, with bit 3 of B).
select: push de
        ld a,c
        rrca
        rrca
        rrca
        and $07
        or b
        ld e,a
        ld a,c
        and $07
        call HIGH+ports-ramcode
        pop de
        ret

megabyte:
        ld c,63                 ; downwards, so that a page that is another's twin ends with the wrong number
        ld b,0
.write: call HIGH+select-ramcode
        ld a,c
        ld ($FFF0),a
        dec c
        jp p,HIGH+.write-ramcode
        ld c,63
        ld d,0
.read:  call HIGH+select-ramcode
        ld a,($FFF0)
        xor c
        or d
        ld d,a
        dec c
        jp p,HIGH+.read-ramcode
        ld a,d
        jp HIGH+back-ramcode

; (after the pages were numbered)
window: ld b,$08
        ld c,42
        call HIGH+select-ramcode
        ld a,($7FF0)
        xor 42
        ld d,a
        ld a,($FFF0)
        xor 7
        or d
        jp HIGH+back-ramcode

lowram: ld a,$23                ; page 3, for good
        ld e,$00
        call HIGH+ports-ramcode
        xor a
        call HIGH+ports-ramcode
        ld a,($FFF0)
        xor 3
        ld d,a
        xor a
        ld e,$10                ; and now RAM at $0000 frees it
        call HIGH+ports-ramcode
        xor a
        call HIGH+ports-ramcode
        ld a,($3FF0)            ; page 0 in both places
        ld b,a
        ld a,($FFF0)
        or b
        or d
        ld d,a
        ld a,$5A
        ld ($3FF0),a
        ld a,($FFF0)
        xor $5A
        or d
        call HIGH+back-ramcode
        ld b,a
        ld a,(MARK)             ; and the ROM's own again
        xor $E2
        or b
        ret

; The track register, written in CP/M with BASIC's ROM out; then as read (H) at its other ports there with BASIC's in,
; (L) in TR-DOS, (D) with neither, where nothing is, and (E) in the system's page
disk:   xor a
        ld e,$20
        call HIGH+ports-ramcode
        ld a,$1C
        out ($BF),a             ; out of its reset
        ld a,$D0
        out ($1F),a             ; and of the command that starts with that
        ex (sp),hl
        ex (sp),hl
        ld a,$2D
        out ($3F),a
        ld a,$10
        call HIGH+ports-ramcode
        in a,($A3)
        ld h,a
        ld a,$10
        ld e,0
        call HIGH+ports-ramcode
        call $3D20
        ld l,a
        in a,($3F)
        ld d,a
        push de
        ld a,$10
        ld e,0
        call HIGH+ports-ramcode
        call $3D30
        pop de
        ld e,a
        push de
        xor a
        call HIGH+back-ramcode
        pop de
        ret

year:   ld a,$10
        ld e,$20
        call HIGH+ports-ramcode
        ld a,$09
        out ($BF),a
        in a,($DF)
        jp HIGH+back-ramcode

; Both halves of page 4 get stripes and page $38 every pair of colours; then a palette for the odd ones.
wide_picture:
        ld a,$04
        ld e,$80
        call HIGH+ports-ramcode
        ld hl,$C000
.dots:  ld (hl),$F0
        inc hl
        ld a,h
        or a
        jr nz,.dots
        xor a
        ld e,$87
        call HIGH+ports-ramcode
        ld hl,$C000
.pairs: ld a,l
        bit 5,h                 ; the even columns have the other half of the pairs
        jr z,.odd
        cpl
.odd:   ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.pairs
        ld b,$11
        ld a,1
.colour:
        out ($FE),a             ; names the colour
        push af
        ld a,b
        out ($7E),a             ; A is the port's high byte too
        add a,$25
        ld b,a
        pop af
        add a,2
        cp 17
        jr c,.colour
.stop:  jr .stop
        include "../common/z80_ram.asm"
ramcode_end:

; ---- what runs from page 5: page 6 at $8000 ----
lowcode:
        ld bc,$DFFD
        ld a,$40
        out (c),a
        ld a,($BFF0)
        xor 6
        ld d,a
        xor a
        out (c),a
        ld a,d
        ret
lowcode_end:

        include "../common/zx48_screen.asm"

t_title: db "VITRINE TEST ROM - PROFI",10,10,0
t_ram:  db "RAM ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_wide: db "  WIDE ",0
t_pages: db 10,"ROM PAGES ",0
t_ram1m: db 10,"64 PAGES OF RAM ",0
t_window: db 10,"PAGE AT 4000 ",0
t_six:  db 10,"PAGE 6 AT 8000 ",0
t_low:  db 10,"RAM AT 0000 ",0
t_disk: db 10,"DISK CONTROLLER ",0
t_clock: db 10,"YEAR ",0
t_keys: db 10,"KEYS",10,0

        org MARK
        db $E2
; BASIC, which the core knows by its first bytes
        org $4000
        db $F3,$AF,$11,$FF,$FF
        org $4000+$3D00
        ld a,$99                ; seen only if TR-DOS isn't
        ret
        org $4000+$3D10
        ld a,$99
        ret
        org $4000+$3D20
        ld a,$99
        ret
        org $4000+$3D30
        ld a,$99
        ret
        org $4000+MARK
        db $E3
; the system: to the editor's page by way of RAM, where TR-DOS's signal ends
        org $8000
        ld hl,$00C3
        ld ($8000),hl
        xor a
        ld ($8002),a
        jp $8000
        org $8000+$3D16
        ld a,(MARK)
        ret
        org $8000+$3D36
        in a,($3F)
        ret
        org $8000+MARK
        db $E0
; TR-DOS
        org $C000+$3D00
        ld a,(MARK)
        ret
        org $C000+$3D10
        xor a
        ld bc,$7FFD
        out (c),a               ; the next instruction comes from the system's page
        org $C000+$3D20
        in a,($3F)
        ret
        org $C000+$3D30
        xor a
        ld bc,$7FFD
        out (c),a
        org $C000+MARK
        db $E1
