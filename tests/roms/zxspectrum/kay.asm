; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for Nemo's KAY-1024: 64K, its four pages as the board has them with the standard jumper (the
; 128's editor, BASIC, the menu, TR-DOS), each with a mark of its own. It writes what it finds on the screen and, as
; characters, in RAM at LOG:
;   the RAM; the loops from one interrupt to the next, the same at either address; the ROM page that each setting of
;   ports $7FFD and $1FFD gives; TR-DOS, in at a fetch from $3Dxx of BASIC and out at one from RAM; the 64 pages of RAM
;   at $C000; page 0 at $0000 for the ROM; and the lock, which stops $7FFD but not $1FFD.
        cpu z80
LOG     equ $B800               ; everything printed
VARS    equ $BE00
FRAMES  equ VARS                ; frame interrupts so far
CURX    equ VARS+2
CURY    equ VARS+3
LOGP    equ VARS+4
SPARE   equ VARS+6
STACK   equ VARS
HIGH    equ $9000               ; code that runs in RAM
LOW     equ $7000               ; where Sinclair's ULA would delay it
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

        ld hl,t_pages
        call print
        ld b,4
        ld c,0
.page:  push bc
        call HIGH+page_mark-ramcode
        call hex
        ld a,' '
        call putc
        pop bc
        inc c
        djnz .page
        ld hl,t_trdos
        call print
        call HIGH+trdos-ramcode
        push af
        ld a,b
        call hex
        ld a,' '
        call putc
        pop af
        call hex
        ld hl,t_ram1m
        call print
        call HIGH+megabyte-ramcode
        call verdict
        ld hl,t_low
        call print
        call HIGH+lowram-ramcode
        call verdict
        ld hl,t_lock
        call print
        call HIGH+lock-ramcode
        call verdict
        ld hl,t_done
        call print
.stop:  halt
        jr .stop

; ---- what runs from RAM: nothing in it calls the ROM ----
ramcode:
        include "../common/zx48_count.asm"

; Port $7FFD = A, port $1FFD = E.
ports:  push bc
        ld bc,$7FFD
        out (c),a
        ld b,$1F
        out (c),e
        pop bc
        ret

; A: the mark of the ROM page that C (0-3: $7FFD's bit 4, $1FFD's bit 3) gives
page_mark:
        ld a,c
        rlca
        rlca
        and $08
        ld e,a
        ld a,c
        rrca
        rrca
        rrca
        rrca
        and $10
        call HIGH+ports-ramcode
        ld a,(MARK)
back:   ld b,a
        xor a
        ld e,a
        call HIGH+ports-ramcode
        ld a,b
        ret

; B: what BASIC's $3D00 answers, which is TR-DOS's; A: the mark that is there again afterwards
trdos:  ld a,$10
        ld e,0
        call HIGH+ports-ramcode
        call $3D00
        ld c,a
        ld a,(MARK)
        call HIGH+back-ramcode
        ld b,c
        ret

; Page C of the 64 at $C000: bits 0-2 and 5 at $7FFD, 3 and 4 at $1FFD.
select: ld a,c
        and $10
        rlca
        rlca
        rlca
        ld e,a
        ld a,c
        and $08
        rlca
        or e
        ld e,a
        ld a,c
        and $20
        rlca
        rlca
        ld d,a
        ld a,c
        and $07
        or d
        jp HIGH+ports-ramcode

megabyte:
        ld c,63                 ; downwards, so that a page that is another's twin ends with the wrong number
.write: call HIGH+select-ramcode
        ld a,c
        ld ($FFF0),a
        dec c
        jp p,HIGH+.write-ramcode
        ld c,63
        ld b,0
.read:  call HIGH+select-ramcode
        ld a,($FFF0)
        xor c
        or b
        ld b,a
        dec c
        jp p,HIGH+.read-ramcode
        ld a,b
        jp HIGH+back-ramcode

lowram: xor a
        ld e,$01
        call HIGH+ports-ramcode
        ld a,$5A
        ld ($0000),a
        ld a,($C000)            ; page 0 is there too
        xor $5A
        ld b,a
        ld a,($0000)
        xor $5A
        or b
        call HIGH+back-ramcode
        ld b,a
        ld a,($0000)            ; and the ROM's DI again
        xor $F3
        or b
        ret

lock:   ld a,$23                ; page 3, for good
        ld e,0
        call HIGH+ports-ramcode
        ld a,$33
        ld ($C000),a
        ld a,$04
        ld e,$10                ; no page 4, but 11
        call HIGH+ports-ramcode
        ld a,$BB
        ld ($C000),a
        xor a
        ld e,a
        call HIGH+ports-ramcode
        ld a,($C000)
        xor $33
        ld b,a
        ld e,$10
        call HIGH+ports-ramcode
        ld a,($C000)
        xor $BB
        or b
        ld b,a
        ld a,(MARK)             ; the ROM's page hasn't moved either
        xor $E0
        or b
        ld e,0
        jp HIGH+back-ramcode
        include "../common/z80_ram.asm"
ramcode_end:

        include "../common/zx48_screen.asm"

t_title: db "VITRINE TEST ROM - KAY-1024",10,10,0
t_ram:  db "RAM ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_low_ram: db "  AT 7000 ",0
t_pages: db 10,"ROM PAGES ",0
t_trdos: db 10,"TR-DOS ",0
t_ram1m: db 10,"64 PAGES OF RAM ",0
t_low:  db 10,"RAM AT 0000 ",0
t_lock: db 10,"LOCK ",0
t_done: db 10,"DONE",10,0

        org MARK
        db $E0
; BASIC
        org $4000+$3D00
        ld a,$99                ; seen only if TR-DOS isn't
        ret
        org $4000+MARK
        db $E1
; the menu
        org $8000+MARK
        db $E2
; TR-DOS
        org $C000+$3D00
        ld a,(MARK)
        ret
        org $C000+MARK
        db $E3
