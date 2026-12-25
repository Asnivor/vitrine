; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Micro-Professor Plus, in the place of its monitor, of the ROM in its socket and of the
; add-on boards' ROMs.
;   1  the RAM, $F000 to $FFFF
;   2  every segment of every one of the twenty places by itself, the places together three segments apart
;   3  the loudspeaker and the green lamp: a low, then a high tone
;   4  the counter that pulls NMI at the fifth fetch after the second 8255's port C bit 4 falls: how many INC A there is
;      time for
;   5  a HALT, which goes on fetching and is ended so too, after 100 loops that light its lamp
;   6  whether there is a ROM in the socket at $2000
;   7  with the printer: the pulses in one round of the head, then a line of slopes
;   8  with the speech board: twelve frames of a voice, and the chip's word that it speaks
;   9  the keys, for ever
; What was found is text at $F100. The keys are a figure for each of the twenty columns, and the last SHIFT and CONTROL.
; In the end the display shows those figures but the last one.
        cpu z80
PLACEA  equ $80                 ; places 1 to 8, low
PLACEB  equ $81                 ; 9 to 16
PLACEC  equ $82                 ; 17 to 20 in bits 0 to 3; bit 4 SHIFT and bit 5 CONTROL come in, low
PPI1    equ $83
SEGA    equ $90                 ; the segments, low
SEGB    equ $91
PORTC   equ $92                 ; bits 0 to 2 the rows, low, 3 the tape; 4 holds NMI off, 5 the sound
PPI2    equ $93
HEAD    equ $CA                 ; bit 7 the motor, 6 to 0 the elements
SENSE   equ $CB                 ; bit 0 a pulse for each column, bit 1 the head is at home
SPEECH  equ $FE
IDLE    equ $FF
RAM     equ $F000
TEXT    equ $F100
F_RAM   equ TEXT+4
F_STEPS equ TEXT+15
F_HALT  equ TEXT+24
F_ROM   equ TEXT+34
F_PULSES equ TEXT+48
F_SPEECH equ TEXT+61
F_KEYS  equ TEXT+72
F_DONE  equ TEXT+95
STACK   equ $FF00
STEPS   equ $FF05
SEEN    equ $FF10               ; twenty columns' keys, and SHIFT and CONTROL

        org $0000
        di
        ld d,0                  ; faults
        jp start

        org $0066
        ld (STEPS),a            ; the count that was reached
        push af
        ld a,IDLE
        out (PORTC),a           ; and NMI goes high again
        pop af
        retn

start:  ld a,$88                ; port C's upper half is an input, the rest are outputs
        out (PPI1),a
        ld a,$81                ; and here its lower half
        out (PPI2),a
        ld a,IDLE
        out (PORTC),a
        call dark
        ld hl,RAM               ; each cell gets its address's bytes mixed, so that a stuck address line shows
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        or l
        jr nz,.fill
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
        ld a,h
        or l
        jr nz,.check
        ld sp,STACK
        ld a,d
        push af
        ld hl,message
        ld de,TEXT
        ld bc,message_end-message
        ldir
        ld hl,SEEN
        ld b,21
.clear: ld (hl),0
        inc hl
        djnz .clear
        pop af
        or a
        ld de,F_RAM
        call nz,fail

        ld c,15                 ; the segment that is lit in the first place
.turn:  push bc
        call first
        ld b,20
.place: push bc
        call light              ; segment C
        ld e,1
        call wait
        call dark
        pop bc
        call onward
        inc c                   ; three on in the next place
        inc c
        inc c
        ld a,c
        cp 16
        jr c,.same
        sub 15
        ld c,a
.same:  djnz .place
        pop bc
        dec c
        jr nz,.turn

        ld b,200                ; 200 half waves of a millisecond, then 255 of half
        ld c,IDLE
.low:   ld a,c
        xor $20
        ld c,a
        out (PORTC),a
        ld e,2
        call wait
        djnz .low
        ld b,255
.high:  ld a,c
        xor $20
        ld c,a
        out (PORTC),a
        ld e,64
.half:  dec e
        jr nz,.half
        djnz .high
        ld a,IDLE
        out (PORTC),a

        ld a,$EF                ; NMI after the fifth fetch from here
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

        ld b,100
.halts: ld a,$EF
        out (PORTC),a
        halt
        djnz .halts
        ld hl,word_good
        ld de,F_HALT
        ld bc,4
        ldir

        ld a,($2000)            ; this same ROM is there, or nothing is
        cp $F3
        jr nz,.none
        ld hl,word_good
        ld de,F_ROM
        ld bc,4
        ldir
.none:  call print
        call speak
        ld hl,word_done
        ld de,F_DONE
        ld bc,4
        ldir

forever: ld hl,SEEN
        ld de,F_KEYS
        exx
        call first
        exx
        ld b,20
.column: in a,(PORTC)
        cpl
        and 7
        call tally
        exx
        ld l,a                  ; the figure's shape
        ld h,0
        add hl,hl
        ld bc,shapes
        add hl,bc
        ld a,(hl)
        out (SEGA),a
        inc hl
        ld a,(hl)
        out (SEGB),a
        ld e,1
        call wait
        call dark
        call onward
        exx
        djnz .column
        in a,(PLACEC)
        cpl
        rrca
        rrca
        rrca
        rrca
        and 3
        call tally
        jr forever

; The keys in A are added to those seen at HL and written as a figure at DE; both move on. A has all those seen.
tally:  or (hl)
        ld (hl),a
        inc hl
        push af
        add a,'0'
        ld (de),a
        inc de
        pop af
        ret

; ---- the display ----
; The first place is chosen; onward goes to the next one. The place is kept in the ports themselves.
first:  ld a,$FE
        out (PLACEA),a
        ld a,$FF
        out (PLACEB),a
        out (PLACEC),a
        ret
onward: push hl
        ld a,$FF
        ld h,a
        in a,(PLACEC)           ; an output reads back
        ld l,a
        in a,(PLACEB)
        ld h,a
        in a,(PLACEA)
        scf
        rla
        out (PLACEA),a
        ld a,h
        rla
        out (PLACEB),a
        ld a,l
        rla
        out (PLACEC),a
        pop hl
        ret
; Segment C, 1 to 15, by itself
light:  push hl
        ld hl,$FFFF
        ld b,c
        scf
        ccf
.on:    adc hl,hl
        scf
        djnz .on
        ld a,l
        out (SEGA),a
        ld a,h
        out (SEGB),a
        pop hl
        ret
dark:   ld a,$FF
        out (SEGA),a
        out (SEGB),a
        ret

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

word_fail: db "FAIL"
word_good: db "GOOD"
word_done: db "DONE"
message: db "RAM GOOD  STEP ..  HALT ....  ROM NONE  PRINTER NONE  SPEECH NONE  KEYS .....................  ...."
message_end:
; the figures 0 to 7: a to f and the middle, low, then the slopes
shapes: dw $FFC0,$FFF9,$FF24,$FF30,$FF19,$FF12,$FF02,$FFF8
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
