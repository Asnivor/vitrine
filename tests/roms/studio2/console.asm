; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What our ROMs for the Studio II and its relations do. The memory is tested, the picture says what is in the cartridge's place,
; the tone sounds, and each key's number shows, the left keypad's on one line and the right one's on the next.
;   WORK     the page with the stack and the words' codes
;   BASE     the picture's page
;   PLANES   1 where a second one, two pages on, gives each dot another bit
;   COLOURS  1 where a CDP1864 has colours at 0B00, and a tone
;   NEXT     where the ROM at 0400 goes on
; A cartridge comes back by way of address 3.

        cpu cdp1802
        org 0
        lbr start
        lbr after

start:  ldw r3,main
        sep r3

page_end: sep r3
page:   ldi 0                   ; RC's page holds each byte's address, then the opposite, and is left at nought
        plo rc
.fill:  glo rc
        str rc
        inc rc
        glo rc
        bnz .fill
        ghi rc
        smi 1
        phi rc
        sex rc
.check: glo rc
        xor
        bnz .bad
        glo rc
        xri $FF
        str rc
        glo rc
        xor
        xri $FF
        bnz .bad
        str rc
        inc rc
        glo rc
        bnz .check
        br page_end
.bad:   ldi 1
        plo rb
        br page_end

main:   ldi 0
        plo rb
        ldw r4,page
        ldi WORK
        phi rc
        sep r4
        ldw r4,page
        ldi BASE
        phi rc
        sep r4
        ldi PLANES
        bz .two
        ldw r4,page
        ldi BASE+2
        phi rc
        sep r4
.two:
        ldw rc,WORK<<8          ; are they two pages, or one twice?
        ldi WORK
        str rc
        ldi BASE
        phi rc
        str rc
        ldi WORK
        phi rc
        ldn rc
        xri WORK
        bz .apart
        ldi 1
        plo rb
.apart: ldi 0
        str rc
        ldi BASE
        phi rc
        ldi 0
        str rc
        ldi COLOURS
        bz .plain
        ldw rc,$0B00            ; every eight dots of a line have another colour, and none is black
.colour: glo rc
        ani 7
        bnz .some
        ldi 7
.some:  str rc
        inc rc
        glo rc
        xri 64
        bnz .colour
.plain:
        lbr shown

        align 256
        include "../common/pixie1802.asm"

shown:  ldw r2,WORK<<8|$FF
        ldw r1,picture
        ldw r4,say
        ldw r5,WORK<<8
        ldw r6,BASE<<8
        ldi 0
        phi r7
        ldi $F0
        plo r7
        ldi 0
        plo r8
        sex r2
        ldi COLOURS
        bz .first
        out 1                   ; the second background; what is sent means nothing
        dec r2
.first: inp 1                   ; the picture
        glo rb
        bnz .fault
        sep r4
        db "RAM GOOD",10,0
        br .rom
.fault: sep r4
        db "RAM FAULT",10,0
.rom:   ldi PLANES
        bz .same
        ldw rc,$0800            ; the Visicom's cartridge is beside its games: nothing answers there without one
        ldn rc
        xri $FF
        lbnz $0800
.same:  lbr $0400

        align 256
        include "../common/say1802.asm"

        org $0400
        sep r4                  ; what the others' cartridge takes the place of
        db "OWN GAMES",10,0
        lbr NEXT

        align 256
after:  sex r2
        ldi 0
        plo rf
.wait:  glo r8                  ; from the twentieth picture to the fortieth
        smi 20
        bnf .wait
        seq
.high:  glo r8
        smi 30
        bnf .high
        ldi $1A                 ; twice as high for the second half, where a port sets it
        str r2
        out 4
        dec r2
.second: glo r8
        smi 40
        bnf .second
        req
        ldi PLANES
        bz .lines
        ldi 48                  ; the second line's dots in the other half of the picture too
        plo rc
.paint: ldi BASE
        phi rc
        ldn rc
        plo rd
        ldi BASE+2
        phi rc
        glo rd
        str rc
        inc rc
        glo rc
        xri 96
        bnz .paint
.lines: ghi r7                  ; the right keypad's line is the next: its place in RA and RB
        adi 48
        phi rb
        plo ra
        ldi $F0
        plo rb
.keys:  ldi 0
        plo rd
        sex r2                  ; (the words leave another there)
.key:   glo rd
        str r2
        out 2
        dec r2
        b3 .left
        b4 .right
        inc rd
        glo rd
        xri 10
        bnz .key
        br .keys
.left:  sep r4
        db 1,0
.held:  b3 .held
        br .keys
.right: glo r6                  ; the two places change over
        str r2
        glo ra
        plo r6
        ldn r2
        plo ra
        glo r7
        str r2
        glo rb
        plo r7
        ldn r2
        plo rb
        ghi r7
        str r2
        ghi rb
        phi r7
        ldn r2
        phi rb
        glo rf                  ; back again, or on to the number?
        bnz .back
        inc rf
        sep r4
        db 1,0
.stay:  b4 .stay
        br .right
.back:  ldi 0
        plo rf
        br .keys
