; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the LC 80s: all of it in the monitor's first 1K, as the oldest has two ROMs of that size.
;   1  the RAM, from $2000 to where it ends
;   2  every segment of every digit by itself
;   3  the loudspeaker and the OUT lamp: a low, then a high tone
;   4  loops counted between two interrupts of the CTC, 50 ms apart
;   5  a HALT, which the CTC's next interrupt ends: the HALT lamp lights
;   6  the keys, for ever
; What was found is text at $2100; the six columns' keys are a figure each. In the end the digits show the loops (four
; of them) and how many keys have been seen (two).
        cpu z80
CTC0    equ $EC
SEGS    equ $F4                 ; the first PIO's port A, low: b, f, a, g, point, c, e, d
COLUMNS equ $F5                 ; port B: bits 2 to 7 choose a digit (the last first) and keys, low; bit 1 is the sound
SEGSC   equ $F6
COLUMNSC equ $F7
ROWS    equ $F9                 ; the other PIO's port B: bits 4 to 7, low
ROWSC   equ $FB
RAM     equ $2000
TEXT    equ $2100
F_RAM   equ TEXT+4
F_K     equ TEXT+12
F_LOOPS equ TEXT+22
F_HALT  equ TEXT+33
F_KEYS  equ TEXT+44
F_DONE  equ TEXT+52
STACK   equ $2200
TICKS   equ $2200               ; the CTC's interrupts so far
LOOPS   equ $2202
COUNT   equ $2204
SHOWN   equ $2208               ; six digits' segments
SEEN    equ $2210               ; six columns' keys, in the upper halves

        org $0000
        di
        ld d,0                  ; faults
        jp start

        org $0010
vectors: dw tick, stray, stray, stray

        org $0066
        retn

start:  ld hl,RAM               ; each cell gets its address's bytes mixed, so that a stuck address line shows
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        bit 2,h                 ; 1K
        jr z,.fill
        ld hl,RAM
.check: ld a,l
        xor h
        cp (hl)
        jr z,.good
        ld d,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jr z,.next
        ld d,1
.next:  inc hl
        bit 2,h
        jr z,.check
.more:  ld (hl),$5A             ; and on, a page at a time, to where nothing answers, at most 4K
        ld a,(hl)
        cp $5A
        jr nz,.end
        ld (hl),$A5
        ld a,(hl)
        cp $A5
        jr nz,.end
        inc h
        ld a,h
        cp $30
        jr nz,.more
.end:   ld sp,STACK
        ld c,h                  ; the page after the last
        ld a,d
        push af
        push bc
        ld hl,message
        ld de,TEXT
        ld bc,message_end-message
        ldir
        ld hl,TICKS
        ld b,$20
.clear: ld (hl),0
        inc hl
        djnz .clear
        pop bc
        pop af
        or a
        ld de,F_RAM
        call nz,fail
        ld a,c
        sub hi(RAM)
        rrca
        rrca
        and $3F
        ld hl,F_K
        call hex

        ld a,$0F                ; outputs
        out (SEGSC),a
        ld a,$CF                ; bits, of which bit 0 is an input, the tape
        out (COLUMNSC),a
        ld a,$01
        out (COLUMNSC),a
        ld a,$4F                ; inputs
        out (ROWSC),a
        ld a,$FF
        out (SEGS),a
        out (COLUMNS),a

        ld b,%01111111          ; the digits from the left: bits 7 to 2
.digit: ld c,%11111110
.segment: ld a,c
        out (SEGS),a
        ld a,b
        out (COLUMNS),a
        ld e,8
        call wait
        rlc c
        jr c,.segment
        rrc b
        bit 1,b
        jr nz,.digit
        ld a,$FF
        out (SEGS),a

        ld b,200                ; 200 half waves of a millisecond, then 255 of half
        ld c,$FF
.low:   ld a,c
        xor $02
        ld c,a
        out (COLUMNS),a
        ld e,1
        call wait
        djnz .low
        ld b,255
.high:  ld a,c
        xor $02
        ld c,a
        out (COLUMNS),a
        ld e,34
.half:  dec e
        jr nz,.half
        djnz .high
        ld a,$FF
        out (COLUMNS),a

        ld a,hi(vectors)        ; the CTC: 256 clocks times 176
        ld i,a
        im 2
        ld a,lo(vectors)
        out (CTC0),a
        ld a,$A7
        out (CTC0),a
        ld a,176
        out (CTC0),a
        ei
        ld hl,TICKS
.first: ld a,(hl)
        or a
        jr z,.first
        ld bc,0
.count: inc bc
        ld a,(hl)
        cp 2
        jr c,.count
        ld (LOOPS),bc
        ld a,b
        ld hl,F_LOOPS
        call hex
        ld a,(LOOPS)
        call hex
        ld a,(TICKS)
        ld b,a
        halt
        ld a,(TICKS)
        sub b
        dec a
        ld de,F_HALT
        call nz,fail
        di
        ld a,$03                ; the CTC rests again
        out (CTC0),a
        ld hl,word_done
        ld de,F_DONE
        ld bc,4
        ldir

forever:
        ld hl,SEEN
        ld de,F_KEYS
        ld b,%01111111
        ld a,0
        ld (COUNT),a
.column: ld a,b
        out (COLUMNS),a
        in a,(ROWS)
        cpl
        and $F0
        or (hl)
        ld (hl),a
        inc hl
        ld c,a
.tally: sla c
        jr nc,.none
        push hl
        ld hl,COUNT
        inc (hl)
        pop hl
.none:  jr nz,.tally
        rrca
        rrca
        rrca
        rrca
        ex de,hl
        call hex.one
        ex de,hl
        rrc b
        bit 1,b
        jr nz,.column
        ld hl,SHOWN
        ld a,(LOOPS+1)
        call two
        ld a,(LOOPS)
        call two
        ld a,(COUNT)
        call two
        ld hl,SHOWN
        ld b,%01111111
.digit: ld a,(hl)
        inc hl
        cpl
        out (SEGS),a
        ld a,b
        out (COLUMNS),a
        ld e,1
        call wait
        ld a,$FF
        out (SEGS),a
        rrc b
        bit 1,b
        jr nz,.digit
        jr forever

tick:   push hl
        ld hl,TICKS
        inc (hl)
        pop hl
stray:  ei
        reti

; E times about 1000 clocks
wait:   push bc
.ms:    ld b,75
.loop:  djnz .loop
        dec e
        jr nz,.ms
        pop bc
        ret
; the word GOOD at DE becomes FAIL
fail:   push bc
        ld hl,word_fail
        ld bc,4
        ldir
        pop bc
        ret

; A as two characters at HL, which moves on
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .one
        pop af
.one:   and $0F
        add a,$90
        daa
        adc a,$40
        daa
        ld (hl),a
        inc hl
        ret
; A as segments at HL, which moves on
two:    push af
        rrca
        rrca
        rrca
        rrca
        call .one
        pop af
.one:   and $0F
        push hl
        ld hl,shapes
        add a,l
        ld l,a
        ld a,(hl)
        pop hl
        ld (hl),a
        inc hl
        ret

word_fail: db "FAIL"
word_done: db "DONE"
message: db "RAM GOOD  K ..  LOOPS ....  HALT GOOD  KEYS ......      "
message_end:
        align 32
shapes: db $E7,$21,$CD,$AD,$2B,$AE,$EE,$25,$EF,$AF,$6F,$EA,$C6,$E9,$CE,$4E
