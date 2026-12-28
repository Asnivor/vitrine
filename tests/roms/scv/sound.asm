; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Super Cassette Vision's sound chip, a uPD1771C: our own program for its 512 words. What comes to port A is the tone's period,
; 08 to FF, or 0 to stop; each new byte is acknowledged by a pulse on port B, which interrupts the processor.
; The addresses in the comments and jumps are words. There is no assembler for this chip here, so the instructions are data.
        cpu upd7801
        org 0
        dw $6010                ; 00 jmp 10
        dw $0401                ; 01 in pa
        dw $DE70                ; 02 teq a,r7       the same as before?
        dw $6005                ; 03 jmp 05
        dw $6001                ; 04 jmp 01
        dw $1271                ; 05 mov r7,a
        dw $0201                ; 06 mov n,a
        dw $3401                ; 07 mvi a,1
        dw $0004                ; 08 out pb
        dw $3400                ; 09 mvi a,0
        dw $0004                ; 0A out pb
        dw $6001                ; 0B jmp 01
        ds $20-$
        dw $2102                ; 10 mvi md0,2      the tone interrupts
        dw $42C0                ; 11 mvi r2,C0      the wave, as bytes from the ROM's start
        dw $4300                ; 12 mvi r3,0
        dw $44E0                ; 13 mvi r4,E0      its loudness
        dw $4500                ; 14 mvi r5,0
        dw $4600                ; 15 mvi r6,0       no noise
        dw $4700                ; 16 mvi r7,0
        dw $6001                ; 17 jmp 01
        ds $40-$
        dw $6040                ; 20 jmp 40         a period below 10
        ds $48-$
        dw $6040                ; 24                below 20
        ds $50-$
        dw $6040                ; 28                below 40
        ds $58-$
        dw $6040                ; 2C                the others
        ds $80-$
        dw $F021                ; 40 adi5 r2,1      round the wave's 32 steps
        dw $1822                ; 41 tbl0 x,(r2)
        dw $1844                ; 42 tbl0 y,(r4)
        dw $3400                ; 43 mvi a,0
        dw $050C                ; 44 mul2, five times
        dw $050C
        dw $050C
        dw $050C
        dw $050C
        dw $1469                ; 49 mix r6
        dw $0502                ; 4A out da
        dw $090F                ; 4B reti
        ds $C0-$                ; 60: half a sine up and half down, a sign and seven bits
        db $0C,$25,$3C,$51,$62,$70,$79,$7E,$7E,$79,$70,$62,$51,$3C,$25,$0C
        db $8C,$A5,$BC,$D1,$E2,$F0,$F9,$FE,$FE,$F9,$F0,$E2,$D1,$BC,$A5,$8C
        db 31,31                ; 70
        ds $400-$
