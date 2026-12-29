; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Z80NE's graphics card: the LX529's SY6545, its PIOs, the transparent update address
; and the four video RAMs (EP2390 slot, Z80NEG). It writes characters with each attribute and a band of graphics, reads
; a word back, moves the cursor, reads the keyboard at PIO 1 port B, rings the beeper, changes to 40 columns and
; writes its report at REPORT in RAM.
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

; Sets the update address to HL and selects register 31, whose accesses move a word and step the address.
point:  push af
        ld a,18
        out ($8C),a
        ld a,h
        out ($8D),a
        ld a,19
        out ($8C),a
        ld a,l
        out ($8D),a
        ld a,31
        out ($8C),a
        pop af
        ret

; Writes the next cell: A = character, D = attributes.
put:    out ($80),a
        push af
        ld a,d
        out ($8E),a
        pop af
; Moves a word, once the last one is done.
move:   push af
        call ready
        out ($8D),a
        call ready
        pop af
        ret
ready:  in a,($8C)
        rla
        jr nc,ready
        ret

; A row: HL = its address, D = attributes, E = its first character; 80 of them.
row:    call point
        ld b,80
        ld a,e
.next:  call put
        inc a
        and $7F
        djnz .next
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
        ld a,$01 ; its bit 1 an output: the columns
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
        ; the screen: all spaces
        ld hl,0
        call point
        ld d,$FF
        ld bc,1920
fill:   ld a,$20
        call put
        dec bc
        ld a,b
        or c
        jr nz,fill
        ; row 0: a title, in normal characters
        ld hl,0
        call point
        ld hl,t_title
title:  ld a,(hl)
        or a
        jr z,titled
        call put
        inc hl
        jr title
titled: ; a row of each attribute, all of which are on at 0: reverse, double brightness, underline, blink
        ld hl,80
        ld de,$FD41
        call row
        ld hl,160
        ld de,$F730
        call row
        ld hl,240
        ld de,$FB20
        call row
        ld hl,320
        ld de,$FE40
        call row
        ; row 5: the second generator's characters
        ld hl,400
        call point
        ld d,$FF
        ld b,80
        ld a,$80
second: call put
        inc a
        djnz second
        ; rows 8 to 11: graphics, a pattern from the three RAMs, half of it bright
        ld hl,640
        call point
        ld bc,320
        ld d,$EF
graph:  ld a,c
        out ($84),a
        cpl
        out ($88),a
        rlca
        rlca
        bit 3,c
        ld d,$EF
        jr z,plain
        ld d,$E7
plain:  call put
        dec bc
        ld a,b
        or c
        jr nz,graph
        ; the first two words back
        ld hl,0
        call point
        in a,($80)
        call move
        in a,($80)
        call putc
        call move
        in a,($80)
        call putc
        in a,($8E)
        call puthex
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
        ; 40 columns: half as many characters to a line, at half the clock
        ld a,2
        out ($89),a
        ld hl,narrow
        ld b,4
cols:   ld a,b
        dec a
        out ($8C),a
        ld a,(hl)
        out ($8D),a
        inc hl
        djnz cols
done:   jr done

t_title: db "Z80NE GRAPHICS TEST",0
crtc_tab: db $0B,$00,$0B,$48,$18,$18,$00,$1A,$28,$57,$50,$6F
narrow: db $24,$2B,$28,$37
pages:  db $00,$40,$80,$DC,$FF

        include "../common/z80_ram_test.asm"
