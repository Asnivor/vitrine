; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Micro-Professor, in the place of its monitor and of the add-on boards' ROMs.
;   1  the RAM, from $1800 to where it ends
;   2  every segment of every digit by itself
;   3  the loudspeaker and the TONE lamp: a low, then a high tone
;   4  the counter that pulls NMI at the fifth fetch after port C's bit 6 falls: how many INC A there is time for
;   5  loops counted between two interrupts of the CTC, 36.6 ms apart, and a HALT that the next one ends
;   6  with the sound board: a register written and read, a tone, the noise
;   7  with the printer: the pulses in one round of the head, then a line of slopes
;   8  with the speech board: twelve frames of a voice, and the chip's word that it speaks
;   9  the keys, for ever
; What was found is text at $1900. The six columns' keys are two figures each, and the last is the user's key. In the
; end the digits show the loops (four of them) and how many keys have been seen (two).
        cpu z80
ROWS    equ $00                 ; the 8255's port A: six rows, low; bit 6 the user's key
SEGS    equ $01                 ; port B: e, g, f, a, b, c, point, d
PORTC   equ $02                 ; bits 0 to 5 the digits (high) and keys (low), 6 holds NMI off, 7 the sound
PPI     equ $03
CTC0    equ $40
AYREAD  equ $C1
AYWRITE equ $C2
AYREG   equ $C3
HEAD    equ $CA                 ; bit 7 the motor, 6 to 0 the elements
SENSE   equ $CB                 ; bit 0 a pulse for each column, bit 1 the head is at home
SPEECH  equ $FE
IDLE    equ $C0
RAM     equ $1800
TEXT    equ $1900
F_RAM   equ TEXT+4
F_K     equ TEXT+12
F_STEPS equ TEXT+21
F_LOOPS equ TEXT+31
F_HALT  equ TEXT+42
F_AY    equ TEXT+51
F_PULSES equ TEXT+65
F_SPEECH equ TEXT+78
F_KEYS  equ TEXT+89
F_DONE  equ TEXT+105
STACK   equ $1B00
TICKS   equ $1B00               ; the CTC's interrupts so far
LOOPS   equ $1B02
COUNT   equ $1B04
STEPS   equ $1B05
SHOWN   equ $1B08               ; six digits' segments
SEEN    equ $1B10               ; six columns' keys, and the user's

        org $0000
        di
        ld d,0                  ; faults
        jp start

        org $0010
vectors: dw tick, stray, stray, stray

        org $0066
        ld (STEPS),a            ; the count that was reached
        push af
        ld a,IDLE
        out (PORTC),a           ; and NMI goes high again
        pop af
        retn

start:  ld a,$90                ; port A is an input, B and C are outputs
        out (PPI),a
        ld a,IDLE
        out (PORTC),a
        xor a
        out (SEGS),a
        ld hl,RAM               ; each cell gets its address's bytes mixed, so that a stuck address line shows
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        bit 5,h                 ; 2K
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
        bit 5,h
        jr z,.check
.more:  ld a,(hl)               ; and on, a page at a time, to where nothing answers, at most to $3000
        cpl
        ld (hl),a
        cp (hl)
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

        ld b,%00100000          ; the digits from the left: bits 5 to 0
.digit: ld a,b
        or IDLE
        out (PORTC),a
        ld c,1
.segment: ld a,c
        out (SEGS),a
        ld e,12
        call wait
        rlc c
        jr nc,.segment
        srl b
        jr nz,.digit
        xor a
        out (SEGS),a

        ld b,200                ; 200 half waves of a millisecond, then 255 of half
        ld c,IDLE
.low:   ld a,c
        xor $80
        ld c,a
        out (PORTC),a
        ld e,2
        call wait
        djnz .low
        ld b,255
.high:  ld a,c
        xor $80
        ld c,a
        out (PORTC),a
        ld e,64
.half:  dec e
        jr nz,.half
        djnz .high
        ld a,IDLE
        out (PORTC),a

        ld a,$80                ; NMI after the fifth fetch from here
        out (PORTC),a
        ld a,0                  ; which this is the first of
        inc a
        inc a
        inc a
        inc a
        inc a
        inc a
        inc a
        inc a
        ld a,(STEPS)
        ld hl,F_STEPS
        call hex

        ld a,hi(vectors)        ; the CTC: 256 clocks times 256
        ld i,a
        im 2
        ld a,lo(vectors)
        out (CTC0),a
        ld a,$A7
        out (CTC0),a
        xor a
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

        call sound
        call print
        call speak
        ld hl,word_done
        ld de,F_DONE
        ld bc,4
        ldir

forever: ld hl,SEEN
        ld de,F_KEYS
        ld b,%11011111          ; the left-hand digit's column first
        xor a
        ld (COUNT),a
.column: ld a,b
        out (PORTC),a
        in a,(ROWS)
        cpl
        and $3F
        call tally
        ld a,b
        rrca
        or IDLE
        ld b,a
        cp $FF
        jr nz,.column
        in a,(ROWS)
        cpl
        and $40
        call tally
        ld hl,SHOWN
        ld a,(LOOPS+1)
        call two
        ld a,(LOOPS)
        call two
        ld a,(COUNT)
        call two
        ld hl,SHOWN
        ld b,%00100000
.digit: ld a,b
        or IDLE
        out (PORTC),a
        ld a,(hl)
        inc hl
        out (SEGS),a
        ld e,2
        call wait
        xor a
        out (SEGS),a
        srl b
        jr nz,.digit
        jr forever

; The keys in A are added to those seen at HL, counted, and written as two figures at DE; both move on.
tally:  or (hl)
        ld (hl),a
        inc hl
        push hl
        ld c,a
        ld hl,COUNT
.next:  srl c
        jr nc,.none
        inc (hl)
.none:  jr nz,.next
        ex de,hl
        call hex
        ex de,hl
        pop hl
        ret

tick:   push hl
        ld hl,TICKS
        inc (hl)
        pop hl
stray:  ei
        reti

; ---- the sound board ----
sound:  ld a,2                  ; channel B's pitch: does it hold two values?
        out (AYREG),a
        ld a,$A5
        out (AYWRITE),a
        in a,(AYREAD)
        cp $A5
        ret nz
        ld a,$5A
        out (AYWRITE),a
        in a,(AYREAD)
        cp $5A
        ret nz
        ld hl,word_good
        ld de,F_AY
        ld bc,4
        ldir
        ld hl,tone
        call registers
        ld e,250
        call wait
        ld hl,noise
        call registers
        ld e,200
        call wait
        ld hl,silence
registers: ld a,(hl)            ; pairs of a register and its value, to $FF
        inc hl
        cp $FF
        ret z
        out (AYREG),a
        ld a,(hl)
        inc hl
        out (AYWRITE),a
        jr registers
tone:   db 0,254, 1,0, 7,$3E, 8,12, $FF
noise:  db 6,12, 7,$37, 8,10, $FF
silence: db 8,0, 7,$3F, $FF

; ---- the printer ----
print:  in a,(SENSE)            ; the head is at home, and there is no pulse without the motor
        and 3
        cp 2
        ret nz
        ld a,$80
        out (HEAD),a
.away:  in a,(SENSE)
        bit 1,a
        jr nz,.away
.back:  in a,(SENSE)
        bit 1,a
        jr z,.back
        ld hl,0                 ; one round, from home to home
.leave: call pulse
        inc hl
        in a,(SENSE)
        bit 1,a
        jr nz,.leave
.round: call pulse
        inc hl
        in a,(SENSE)
        bit 1,a
        jr z,.round
        push hl
        ld a,h
        ld hl,F_PULSES
        call hex
        pop de
        ld a,e
        call hex
        ld b,14                 ; the first column
.start: call pulse
        djnz .start
        ld b,126
        ld c,%01000000
.column: ld a,c
        or $80
        out (HEAD),a
        call pulse
        srl c                   ; a slope down, and again
        jr nz,.same
        ld c,%01000000
.same:  djnz .column
        ld a,$80
        out (HEAD),a
.home:  in a,(SENSE)            ; on to its next time at home
        bit 1,a
        jr z,.home
        xor a
        out (HEAD),a
        ret
; To the end of the next pulse.
pulse:  in a,(SENSE)
        rrca
        jr nc,pulse
.high:  in a,(SENSE)
        rrca
        jr c,.high
        ret

; ---- the speech board ----
speak:  ld b,16                 ; nine of these reset it, whatever it was doing
.reset: ld a,$FF
        out (SPEECH),a
        ld e,2
        call wait
        djnz .reset
        in a,(SPEECH)           ; it is silent and its buffer is empty and low
        and $E0
        cp $60
        ret nz
        ld a,$60                ; Speak External
        out (SPEECH),a
        ld hl,voice
        ld b,voice_end-voice
.byte:  ld a,(hl)               ; the chip makes the processor wait while its buffer is full
        inc hl
        out (SPEECH),a
        djnz .byte
        in a,(SPEECH)
        rlca
        ld de,F_SPEECH
        jp nc,fail
.end:   in a,(SPEECH)
        rlca
        jr c,.end
        ld hl,word_good
        ld de,F_SPEECH
        ld bc,4
        ldir
        ret

; E times about 1000 clocks
wait:   push bc
.ms:    ld b,75
.loop:  djnz .loop
        dec e
        jr nz,.ms
        pop bc
        ret
; the word at DE becomes FAIL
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
word_good: db "GOOD"
word_done: db "DONE"
message: db "RAM GOOD  K ..  STEP ..  LOOPS ....  HALT GOOD  AY NONE  PRINTER NONE  SPEECH NONE  KEYS ..............  ...."
message_end:
        align 32
shapes: db $BD,$30,$9B,$BA,$36,$AE,$AF,$38,$BF,$BE,$3F,$A7,$8D,$B3,$8F,$0F
; made by hand: pitch rising, loudness up and down, the filter still
voice:
        db $4C,$49,$CE,$C3,$C3,$1D,$1B,$2D,$39,$0F,$0F,$77
        db $9C,$8C,$E4,$3C,$3C,$DC,$71,$B3,$92,$F3,$F0,$70
        db $C7,$C3,$49,$CE,$C3,$C3,$1D,$0F,$2F,$39,$0F,$0F
        db $77,$3C,$82,$E4,$3C,$3C,$DC,$71,$8B,$92,$F3,$F0
        db $70,$C7,$25,$49,$CE,$C3,$C3,$1D,$87,$2C,$39,$0F
        db $0F,$77,$AC,$8A,$E4,$3C,$3C,$DC,$31,$AB,$92,$F3
        db $F0,$70,$C7,$0F,$00,$00,$00,$00
voice_end:
