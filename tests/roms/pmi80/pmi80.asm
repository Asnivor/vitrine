; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the PMI-80: 1K in the monitor's place.
;   1  the 1K of RAM at $1C00
;   2  every segment of every digit by itself
;   3  scans of the keys counted while the first one is held: the processor's speed
;   4  the keys, for ever, and the I key's RST 7
; What was found is text at $1D00; the nine lines' keys are a figure each. In the end the digits show the scans (four of
; them) and how many keys have been seen (two); the last three stay dark.
        cpu 8080
SEGS    equ $F8                 ; port A: segments a to g, low
PORTC   equ $FA                 ; bits 0 to 3: the digit and the line of keys, turned over; bits 4 to 6: keys, low
CONTROL equ $FB
RAM     equ $1C00
TEXT    equ $1D00
F_RAM   equ TEXT+4
F_LOOPS equ TEXT+16
F_RST   equ TEXT+28
F_KEYS  equ TEXT+39
F_DONE  equ TEXT+50
STACK   equ $1E00
SEEN    equ $1E00               ; nine lines' keys
SHOWN   equ $1E10               ; six digits' segments
COUNT   equ $1E18               ; keys seen
LOOPS   equ $1E1A
LINES   equ 9

        org $0000
        di
        mvi d,0                 ; faults
        jmp start

        org $0038               ; the I key; one is enough
        push h
        lxi h,'G'+'O'*256
        shld F_RST
        lxi h,'O'+'D'*256
        shld F_RST+2
        pop h
        ret

start:  lxi h,RAM               ; each cell gets its address's bytes mixed, so that a stuck address line shows
.fill:  mov a,l
        xra h
        mov m,a
        inx h
        mov a,h
        cpi $20
        jnz .fill
        lxi h,RAM
.check: mov a,l
        xra h
        cmp m
        jz .good
        mvi d,1
.good:  cma
        mov m,a
        cmp m
        jz .next
        mvi d,1
.next:  inx h
        mov a,h
        cpi $20
        jnz .check
        lxi sp,STACK
        lxi h,SEEN
        mvi b,32
        xra a
.clear: mov m,a
        inx h
        dcr b
        jnz .clear
        push d
        lxi h,message
        lxi d,TEXT
        mvi b,message_end-message
        call copy
        pop d
        mov a,d
        ora a
        jz .fine
        lxi h,word_fail
        lxi d,F_RAM
        mvi b,4
        call copy
.fine:  mvi a,$8A               ; A out, B in, C's upper half in and its lower out
        out CONTROL

        mvi b,0
.digit: mvi a,$FF
        out SEGS
        mov a,b
        cma
        ani $0F
        out PORTC
        mvi c,1
.segment: mov a,c
        cma
        out SEGS
        mvi e,8
        call wait
        mov a,c
        rlc
        mov c,a
        cpi $80
        jnz .segment
        inr b
        mov a,b
        cpi LINES
        jnz .digit
        lxi h,word_done
        lxi d,F_DONE
        mvi b,4
        call copy

        ei
.first: call scan
        jz .first
        lxi h,0
.count: inx h
        push h
        call scan
        pop h
        jnz .count
        shld LOOPS

forever:
        call scan
        lxi h,F_LOOPS
        lda LOOPS+1
        call hex
        lda LOOPS
        call hex
        lxi h,SHOWN
        lda LOOPS+1
        call two
        lda LOOPS
        call two
        lda COUNT
        call two
        lxi h,SHOWN
        mvi b,0
.digit: mov a,b
        cma
        ani $0F
        out PORTC
        mov a,m
        cma
        out SEGS
        mvi e,1
        call wait
        mvi a,$FF
        out SEGS
        inx h
        inr b
        mov a,b
        cpi 6
        jnz .digit
        jmp forever

; all the lines: each key is kept and counted. Not zero while one is down
scan:   mvi a,$FF
        out SEGS
        lxi h,SEEN
        lxi b,0                 ; B: any key, C: how many have been seen
        mvi e,0
.line:  mov a,e
        cma
        ani $0F
        out PORTC
        in PORTC
        cma
        ani $70
        mov d,a
        ora b
        mov b,a
        mov a,d
        ora m
        mov m,a
        rlc
.tally: rlc
        jnc .none
        inr c
.none:  ani $E0                 ; three keys at most
        jnz .tally
        mov a,m
        rrc
        rrc
        rrc
        rrc
        ori '0'
        push h
        mov d,a
        mvi a,lo(F_KEYS)
        add e
        mov l,a
        mvi h,hi(F_KEYS)
        mov m,d
        pop h
        inx h
        inr e
        mov a,e
        cpi LINES
        jnz .line
        mov a,c
        sta COUNT
        mov a,b
        ora a
        ret

; B bytes from HL to DE
copy:   mov a,m
        stax d
        inx h
        inx d
        dcr b
        jnz copy
        ret

; E times about 1000 clocks
wait:   push b
.ms:    mvi b,65
.loop:  dcr b
        jnz .loop
        dcr e
        jnz .ms
        pop b
        ret

; A as two characters at HL, which moves on
hex:    push psw
        rrc
        rrc
        rrc
        rrc
        call .one
        pop psw
.one:   ani $0F
        adi $90
        daa
        aci $40
        daa
        mov m,a
        inx h
        ret
; A as segments at HL, which moves on
two:    push psw
        rrc
        rrc
        rrc
        rrc
        call .one
        pop psw
.one:   ani $0F
        push h
        lxi h,shapes
        add l
        mov l,a
        mov a,m
        pop h
        mov m,a
        inx h
        ret

word_fail: db "FAIL"
word_done: db "DONE"
message: db "RAM GOOD  SCANS ....  RST 7 NONE  KEYS .........      "
message_end:
        align 32
shapes: db $3F,$06,$5B,$4F,$66,$6D,$7D,$07,$7F,$6F,$77,$7C,$39,$5E,$79,$71
