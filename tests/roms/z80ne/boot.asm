; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Z80NE's LX390 boot EPROM slot (EP1390, Z80NETF): pages of the 56K RAM, the LX388's
; video RAM, the LX387 keyboard, the NMI one-shot, the LX385's UART reading a tape, and the FD1771 reading sector 0 of
; the ten-sector FM test disk into 4000-40FF. The report is at REPORT in RAM.
        cpu z80
        org $F000

VPTR    equ $5F80
KEYLAST equ $5F82
NMIS    equ $5F83
EBCOUNT equ $5F84
FAULT   equ $5F86
PGL     equ $5F88
STATUS  equ $5F90
REPORT  equ $5E00

        jp start

putc:   push af
        push bc
        push hl
        ld hl,(VPTR)
        ld bc,$EC00
        add hl,bc
        ld (hl),a
        ld hl,(VPTR)
        ld bc,REPORT
        add hl,bc
        ld (hl),a
        ld hl,(VPTR)
        inc hl
        ld (VPTR),hl
        pop hl
        pop bc
        pop af
        ret

puthex: push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,$30
        cp $3A
        jr c,putc
        add a,7
        jp putc

putstr: ld a,(hl)
        or a
        ret z
        inc hl
        call putc
        jr putstr

nmi:    push af
        ld a,(NMIS)
        inc a
        ld (NMIS),a
        pop af
        retn

start:  di
        ld sp,$5F7E
        xor a
        ld (VPTR),a
        ld (VPTR+1),a
        ld (FAULT),a
        ld hl,pages
ramloop:
        ld (PGL),hl
        ld a,(hl)
        cp $FF
        jr z,ramdone
        ld d,a
        ld c,1
        ld ix,ramstep
        jp ram_test
ramstep:
        ld a,e
        ld hl,FAULT
        or (hl)
        ld (hl),a
        ld hl,(PGL)
        inc hl
        jr ramloop
ramdone:
        ld hl,$EC00
        ld de,$EC01
        ld bc,511
        ld (hl),$20
        ldir
        ld hl,REPORT
        ld de,REPORT+1
        ld bc,63
        ld (hl),$20
        ldir
        xor a
        ld (VPTR),a
        ld (VPTR+1),a
        ld a,(FAULT)
        add a,'0'
        call putc
        ld a,' '
        call putc
        ld hl,t_title
        call putstr
        ; NMI one-shot
        ld a,$C3
        ld ($0066),a
        ld hl,nmi
        ld ($0067),hl
        xor a
        out ($F8),a
        ld b,64
delay:  djnz delay
        ld a,'N'
        call putc
        ld a,(NMIS)
        call puthex
        ; the UART from the tape
        ld a,$10
        out ($EF),a
        ld b,4
rdloop: ld de,$6000
waitdav:
        in a,($EF)
        bit 4,a
        jr nz,gotbyte
        dec de
        ld a,d
        or e
        jr nz,waitdav
        ld a,'-'
        call putc
        jr rdnext
gotbyte:
        ld a,$11
        out ($EF),a
        in a,($EE)
        call putc
rdnext: dec b
        jr nz,rdloop
        ; keyboard at EA
        ld a,$FF
        ld (KEYLAST),a
        ld de,$3000
keyloop:
        in a,($EA)
        bit 7,a
        jr z,nostrobe
        and $7F
        ld hl,KEYLAST
        cp (hl)
        jr z,nostrobe
        ld (hl),a
        push af
        ld a,'K'
        call putc
        pop af
        call puthex
nostrobe:
        dec de
        ld a,d
        or e
        jr nz,keyloop
        ; the floppy: motor on, restore, read sector 0 of track 0 to 4000h
        ld a,1
        out ($D6),a
        ld b,0
spin:   djnz spin
        ld a,$0B
        out ($D0),a
        ld de,$4000
wbusy:  in a,($D0)
        bit 0,a
        jr z,restored
        dec de
        ld a,d
        or e
        jr nz,wbusy
restored:
        xor a
        out ($D1),a
        out ($D2),a
        ld a,$88
        out ($D0),a
        ld hl,$4000
        ld c,0
rb:     ld de,$4000
wdrq:   in a,($D0)
        bit 1,a
        jr nz,havebyte
        bit 0,a
        jr z,endrd
        dec de
        ld a,d
        or e
        jr nz,wdrq
        jr endrd
havebyte:
        in a,($D7)
        ld (hl),a
        inc hl
        dec c
        jr nz,rb
endrd:  in a,($D0)
        bit 0,a
        jr nz,endrd
        ld (STATUS),a
        ld a,'D'
        call putc
        ld a,(STATUS)
        call puthex
        done:   jr done

t_title: db "Z80NETF TEST ",0
pages:  db $00,$40,$80,$DC,$FF

        include "../common/z80_ram_test.asm"
