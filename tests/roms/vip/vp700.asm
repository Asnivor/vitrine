; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the VP-700, the BASIC board of the COSMAC VIP, which has 4K at 0 and so the space for what vip.asm can't
; do: it tests the memory above itself, counts loops in a picture, colours the picture, plays whatever sound board there is
; and shows the keypad and the typewriter's letters.

        cpu cdp1802
BASE    equ $10
LIMIT   equ $80

        org 0
        ldw r3,start
        sep r3
start:
        include "../common/ram1802.asm"
        ldw r1,picture
        ldw r2,PICTURE+$03FF
        ldw r4,say
        ldw r5,CODES
        ldw r6,PICTURE
        ldw r7,$00F0
        ldw r8,0
        lbr main

        align 256
        include "../common/pixie1802.asm"
        include "../common/say1802.asm"

        align 256
main:   sex r2
        inp 1                   ; the picture
        sep r4
        db "RAM ",0
        ghi rb
        smi BASE
        plo rd
        sep r4
        db 2,1,' ',0
        glo rb
        bnz .bad
        sep r4
        db "GOOD",0
        br .loops
.bad:   sep r4
        db "FAULT",0

.loops: sep r4
        db 10,"LOOPS ",0
        ldi 0                   ; how many of these in a picture
        plo rd
        phi rd
        sex r2
        glo r8
        str r2
.first: glo r8
        xor
        bz .first
        glo r8
        str r2
.count: inc rd
        glo r8
        xor
        bz .count
        glo rd
        phi ra
        ghi rd
        plo rd
        sep r4
        db 2,1,0
        ghi ra
        plo rd
        sep r4
        db 2,1,10,0

        ldw rc,$C000            ; the VP-590: a colour for every byte of four lines, and another background
.colour: sex r2
        glo rc
        shr
        shr
        shr
        shr
        shr
        str r2
        glo rc
        add
        ori 1
        str rc
        inc rc
        glo rc
        bnz .colour
        out 5
        dec r2
        lbr sounds

        align 256
sounds: ldw rc,$8013            ; the VP-550: both voices on, at their loudest
        ldi $1B
        str rc
        ldi $23
        plo rc
        ldi $1F
        str rc
        ldi $30                 ; and not its interrupt, which the colours' addresses have set as well
        plo rc
        ldi 0
        str rc
        seq                     ; the voices sound with Q
        ldi $20
        plo ra
.pitch: glo ra                  ; seven pitches, for the VP-595 by a port and for the VP-550 by its addresses
        str r2
        sex r2
        out 3
        dec r2
        ldi $01
        plo rc
        glo ra
        str rc
        inc rc
        shl
        str rc
        glo r8
        adi 8
        str r2
.hold:  glo r8
        xor
        bnz .hold
        glo ra
        adi $20
        plo ra
        bnz .pitch
        req

        sep r4
        db "DONE",10,0
        ldi 0
        plo ra                  ; the last letter typed
keys:   ldi 0
        plo rd
        ldw r5,CODES+$80
        ldw r6,PICTURE+3*48
        ldw r7,$90F0
.key:   glo rd                  ; the sixteen keys of the pad
        str r2
        sex r2
        out 2
        dec r2
        b3 .down
        sep r4
        db " ",0
        br .next
.down:  sep r4
        db 1,0
.next:  inc rd
        glo rd
        xri 16
        bnz .key
        bn4 .show               ; the typewriter's letter
        sex r2
        inp 3
        plo ra
.show:  sep r4
        db 10,"CODE ",0
        glo ra
        plo rd
        sep r4
        db 2,1,0
        br keys
