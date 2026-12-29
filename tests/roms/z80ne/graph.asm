; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Z80NE's graphics card: the LX529's SY6545, its PIOs, the transparent update address
; and the four video RAM planes (EP2390 slot, Z80NEG). It writes characters and attributes into the screen, moves the
; cursor, reads the keyboard at PIO 1 port B, rings the beeper, and writes its report at REPORT in RAM.
        cpu z80
        org $F000

VPTR    equ $5F80
FAULT   equ $5F86
PGL     equ $5F88
REPORT  equ $5E00

        jp start

; A to the report.
putc:   push af
        push bc
        push hl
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

; A cell: HL = its address, A = character, D = attribute. Through the update address and CRTC register 31.
putcell:
        push af
        push bc
        ld a,0x18
        out ($8C),a
        ld a,h
        and 0x07
        out ($8D),a
        ld a,0x19
        out ($8C),a
        ld a,l
        out ($8D),a
        ld a,0x1f
        out ($8C),a
        pop bc
        pop af
        out ($80),a
        ld a,d
        out ($8E),a
        xor a
        out ($8D),a
        ret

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
        ; the PIOs: port A bidirectional for the three planes, port B as the card wires it
        ld a,$8F
        out ($82),a
        out ($86),a
        out ($8A),a
        ld a,$CF
        out ($83),a
        xor a
        out ($83),a
        ld a,$CF
        out ($87),a
        ld a,$FF
        out ($87),a
        ld a,$CF
        out ($8B),a
        ld a,$01
        out ($8B),a
        ; CRTC registers R11 down to R0, then R12 to R19 as nought, then R31 selected
        ld hl,crtc_tab
        ld b,12
crtcw:  ld a,b
        dec a
        out ($8C),a
        ld a,(hl)
        out ($8D),a
        inc hl
        djnz crtcw
        ld b,8
crtcz:  ld a,b
        add a,11
        out ($8C),a
        xor a
        out ($8D),a
        djnz crtcz
        ; the screen: all spaces, attribute bright normal
        ld hl,0
        ld bc,1920
fill:   ld a,$20
        ld d,$FF
        call putcell
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,fill
        ; row 0: normal characters
        ld hl,0
        ld de,t_title
tit:    ld a,(de)
        or a
        jr z,titend
        ld d,$FF
        call putcell
        inc hl
        inc de
        jr tit
titend:
        ; row 1: inverse
        ld hl,80
        ld b,80
        ld a,$41
invr:   ld d,$FE
        call putcell
        inc hl
        inc a
        djnz invr
        ; row 2: bright
        ld hl,160
        ld b,80
        ld a,$30
brir:   ld d,$F7
        call putcell
        inc hl
        inc a
        djnz brir
        ; row 3: the generator's graphic characters 80-9F
        ld hl,240
        ld b,32
        ld a,$80
grar:   ld d,$FF
        call putcell
        inc hl
        inc a
        djnz grar
        ; cursor at cell 94 (row 1, column 14): R14/R15, R10/R11 are 0/11 from the table
        ld a,$0E
        out ($8C),a
        xor a
        out ($8D),a
        ld a,$0F
        out ($8C),a
        ld a,94
        out ($8D),a
        ; the beeper once
        ld a,$07
        out ($8F),a
        ; the keyboard: PIO 1 port B, bit 7 low while a key is held
        ld de,$3000
keyloop:
        in a,($85)
        bit 7,a
        jr nz,knext
        cpl
        and $7F
        push af
        ld a,'K'
        call putc
        pop af
        push af
        call puthex
        pop af
        ; wait for its release
        ld de,$2000
kwait:  in a,($85)
        bit 7,a
        jr z,kwait
        jr kdone
knext:  dec de
        ld a,d
        or e
        jr nz,keyloop
kdone:  ld a,'!'
        call putc
done:   jr done

t_title: db "Z80NE GRAPHICS TEST ",0
crtc_tab: db $0B,$00,$0B,$48,$18,$18,$00,$1A,$28,$57,$50,$6F
pages:  db $00,$40,$80,$DC,$FF

        include "../common/z80_ram_test.asm"
