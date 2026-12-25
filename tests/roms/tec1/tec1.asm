; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the TEC-1 and the TEC-1A: 2K in the monitor's place. In order:
;   1  the RAM, from $0800 to where it ends
;   2  every segment of every digit by itself
;   3  the loudspeaker: a low, then a high tone
;   4  the keys, for ever: each one's code comes from the encoder with an NMI. The loops counted between the first two
;      are the processor's speed
; What was found is text at $0900: a key's place there has a 1, or an S when SHIFT was down with it. In the end the
; digits show the loops (four of them) and how many keys have been seen (two).
        cpu z80
KEYS    equ 0                   ; the encoder: bits 0 to 4, and bit 5 low with SHIFT
DIGITS  equ 1                   ; bit 7: the loudspeaker
SEGS    equ 2
RAM     equ $0800
TEXT    equ $0900
F_RAM   equ TEXT+4
F_K     equ TEXT+12
F_LOOPS equ TEXT+22
F_KEYS  equ TEXT+33
F_DONE  equ TEXT+55
STACK   equ $0A00
PRESSES equ $0A00               ; NMIs so far
COUNT   equ $0A01               ; keys seen
LOOPS   equ $0A02
SHOWN   equ $0A04               ; six digits' segments

        org $0000
        di
        ld d,0                  ; faults
        jp start

        org $0038
        ei
        ret

        org $0066               ; a key
        push af
        push hl
        in a,(KEYS)
        ld h,a
        and $1F
        add a,lo(F_KEYS)
        ld l,a
        ld a,h
        ld h,hi(F_KEYS)
        bit 5,a
        ld a,'1'
        jr nz,.plain
        ld a,'S'
.plain: bit 4,(hl)              ; a 1 or an S has it, a point has not
        jr nz,.known
        push hl
        ld hl,COUNT
        inc (hl)
        pop hl
.known: ld (hl),a
        ld hl,PRESSES
        inc (hl)
        pop hl
        pop af
        retn

start:  ld hl,RAM               ; each cell gets its address's bytes mixed, so that a stuck address line shows
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        bit 4,h                 ; 2K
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
        bit 4,h
        jr z,.check
.more:  ld (hl),$5A             ; and on, a page at a time, to where nothing answers
        ld a,(hl)
        cp $5A
        jr nz,.end
        ld (hl),$A5
        ld a,(hl)
        cp $A5
        jr nz,.end
        inc h
        ld a,h
        cp $40
        jr nz,.more
.end:   ld sp,STACK
        ld c,h                  ; the page after the last
        ld a,d
        push af
        ld hl,message
        ld de,TEXT
        push bc
        ld bc,message_end-message
        ldir
        pop bc
        xor a
        ld (PRESSES),a
        ld (COUNT),a
        ld (LOOPS),a
        ld (LOOPS+1),a
        pop af
        or a
        jr z,.fine
        ld hl,word_fail
        ld de,F_RAM
        ld bc,4
        ldir
.fine:  ld a,c
        sub hi(RAM)
        rrca
        rrca
        and $3F
        ld hl,F_K
        call hex

        ld b,%00001000          ; the digits from the left: bits 3 to 0, then 5 and 4
.digit: ld c,1
.segment: ld a,c
        out (SEGS),a
        ld a,b
        out (DIGITS),a
        ld e,8
        call wait
        rlc c
        jr nc,.segment
        ld a,b
        rrca
        jr nc,.set
        ld a,%00100000
.set:   ld b,a
        cp %00001000
        jr nz,.digit
        xor a
        out (SEGS),a

        ld b,200                ; 200 half waves of a millisecond, then 255 of half
        ld c,0
.low:   ld a,c
        xor $80
        ld c,a
        out (DIGITS),a
        ld e,1
        call wait
        djnz .low
        ld b,255
.high:  ld a,c
        xor $80
        ld c,a
        out (DIGITS),a
        ld e,38
.half:  dec e
        jr nz,.half
        djnz .high
        xor a
        out (DIGITS),a
        ld (PRESSES),a
        ld hl,word_done
        ld de,F_DONE
        ld bc,4
        ldir

        ld hl,PRESSES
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

forever:
        ld hl,SHOWN
        ld a,(LOOPS+1)
        call two
        ld a,(LOOPS)
        call two
        ld a,(COUNT)
        call two
        ld hl,SHOWN
        ld b,%00001000
.digit: ld a,(hl)
        inc hl
        out (SEGS),a
        ld a,b
        out (DIGITS),a
        ld e,1
        call wait
        xor a
        out (DIGITS),a
        ld a,b
        rrca
        jr nc,.set
        ld a,%00100000
.set:   ld b,a
        cp %00001000
        jr nz,.digit
        jr forever

; E times about 1000 clocks
wait:   push bc
.ms:    ld b,75
.loop:  djnz .loop
        dec e
        jr nz,.ms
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
message: db "RAM GOOD  K ..  LOOPS ....  KEYS ....................      "
message_end:
        align 32
; the segments a, f, g, b, point, c, e, d from bit 0
shapes: db $EB,$28,$CD,$AD,$2E,$A7,$E7,$29,$EF,$AF,$6F,$E6,$C3,$EC,$C7,$47
