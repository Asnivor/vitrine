; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the MK14: 512 bytes in SCIOS's place.
;   1  the 256 bytes of RAM at $0F00, those at $0B00, and the INS8154's 128 at $0880
;   2  the 512 bytes at $0200 get all the characters, for the VDU, where there is memory
;   3  every segment of every digit by itself
;   4  the loudspeaker on flag 0: a low, then a high tone
;   5  the keys, for ever. Passes are counted while the first one is held: the processor's speed
; What was found is text at $0F20: + for good and - for bad or not there. The eight digits' keys are a figure each,
; from the right-hand digit's on, and each digit shows its own.
        cpu scmp
SEEN    equ 0                   ; from $0F00: eight digits' keys, in the upper halves
DIGIT   equ 8
SEGMENT equ 9
KEYS    equ 10
CHARACTER equ 11
ANY     equ 12
COUNT   equ 13                  ; passes with the first key down
OVER    equ 14                  ; it has been let go
TEXT    equ $20
T_RAM1  equ TEXT+4
T_RAM2  equ TEXT+10
T_8154  equ TEXT+16
T_KEYS  equ TEXT+23
T_LOOPS equ TEXT+40
T_DONE  equ TEXT+43

        org $0000
        nop                     ; the first instruction is the one at 1
        ldi hi(test-1)
        xpah p3
        ldi lo(test-1)
        xpal p3
        ldi $0F
        xpah p1
        ldi $80
        xpal p1
        ldi 0
        xae
        xppc p3
        xae
        ldi hi(message)
        xpah p2
        ldi lo(message)
        xpal p2
        ldi $20
        xpal p1
copy:   ld @1(p2)
        jz copied
        st @1(p1)
        jmp copy
copied: ldi 0
        xpal p1
        lde
        st T_RAM1(p1)
        ldi $0B
        xpah p1
        ldi $80
        xpal p1
        ldi 0
        xae
        xppc p3
        xae
        ldi $0F
        xpah p1
        ldi 0
        xpal p1
        lde
        st T_RAM2(p1)
        ldi $09                 ; with E from $80 on, $0880 to $08FF
        xpah p1
        ldi 0
        xpal p1
        ldi $80
        xae
        xppc p3
        xae

        ldi $03
        xpah p1
        ldi $80
        xpal p1
        ldi $02
        xpah p2
        ldi $80
        xpal p2
        lde
        xpah p3                 ; the last result waits in P3's upper half
        ldi 0
        xae
vdu:    lde
        st e(p1)
        st e(p2)
        ccl
        adi 1
        xae
        lde
        jnz vdu
        ldi $0F
        xpah p1
        ldi 0
        xpal p1
        xpah p3
        st T_8154(p1)
        ldi 15
clear:  xae
        ldi 0
        st e(p1)
        lde
        scl
        cai 1
        jp clear

        ldi $0D
        xpah p2
        ldi 0
        xpal p2
        ldi 7
        st DIGIT(p1)
digit:  ldi 1
walk:   st SEGMENT(p1)
        ld DIGIT(p1)
        xae
        ld SEGMENT(p1)
        st e(p2)
        dly 16
        ld SEGMENT(p1)
        ccl
        add SEGMENT(p1)
        jnz walk
        st e(p2)
        dld DIGIT(p1)
        jp digit

        ldi 0
        xae
low:    csa
        xri 1
        cas
        ldi 0
        dly 2
        lde
        ccl
        adi 1
        xae
        lde
        jnz low
high:   csa
        xri 1
        cas
        ldi 0
        dly 1
        lde
        ccl
        adi 1
        xae
        lde
        jnz high

        ldi hi(tables)
        xpah p3
        ldi lo(tables)
        xpal p3
forever: ldi 0
        st ANY(p1)
        ldi 7
        st DIGIT(p1)
line:   ld DIGIT(p1)
        xae
        ld e(p2)
        xri $FF
        ani $F0
        st KEYS(p1)
        or ANY(p1)
        st ANY(p1)
        ld KEYS(p1)
        or e(p1)
        st e(p1)
        sr
        sr
        sr
        sr
        st KEYS(p1)
        xae
        ld e(p3)
        st CHARACTER(p1)
        ld DIGIT(p1)
        ccl
        adi T_KEYS
        xae
        ld CHARACTER(p1)
        st e(p1)
        ld KEYS(p1)
        ori 16
        xae
        ld e(p3)
        st CHARACTER(p1)
        ld DIGIT(p1)
        xae
        ld CHARACTER(p1)
        st e(p2)
        ldi 100
        dly 0
        ldi 0
        st e(p2)
        dld DIGIT(p1)
        jp line
        ld ANY(p1)
        jz up
        ld OVER(p1)
        jnz back
        ild COUNT(p1)
back:   jmp forever
up:     ld COUNT(p1)
        jz back
        st OVER(p1)
        ani $0F
        xae
        ld e(p3)
        st T_LOOPS+1(p1)
        ld COUNT(p1)
        sr
        sr
        sr
        sr
        xae
        ld e(p3)
        st T_LOOPS(p1)
        ldi 'E'
        st T_DONE(p1)
        ldi 'N'
        st T_DONE+1(p1)
        ldi 'D'
        st T_DONE+2(p1)
        jmp back

; RAM at P1 plus E, from E as it comes up to $FF; + or - comes back. P2's lower half is used
testbad: ldi '-'
testend: xppc p3
test:   lde
        xpal p2
        lde
fill:   xri $55
        st e(p1)
        lde
        ccl
        adi 1
        xae
        lde
        jnz fill
        ldi 0
        xpal p2
        xae
check:  lde
        xri $55
        xor e(p1)
        jnz testbad
        lde
        xri $AA
        st e(p1)
        lde
        xri $AA
        xor e(p1)
        jnz testbad
        lde
        ccl
        adi 1
        xae
        lde
        jnz check
        ldi '+'
        jmp testend

tables: db "0123456789ABCDEF"
        db $3F,$06,$5B,$4F,$66,$6D,$7D,$07,$7F,$6F,$77,$7C,$39,$5E,$79,$71
message: db "RAM + RAM2+ 8154+ KEYS ........  PASSES ..    ",0
