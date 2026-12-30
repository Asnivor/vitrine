; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Amstrad CPC 464, 664 and 6128, in place of their operating system, and for the Plus range,
; as the first bank of its cartridge. What it does is in body.asm; here is what only the Plus has, its ASIC: the page of
; registers, the interrupt at a line, sixteen sprites, the split screen and the sound channels that read their own notes.
        cpu z80
        include body.asm

PAGE    equ $4000               ; the ASIC's registers, where they are mapped
COLOURS equ $6400
LINE    equ $6800
SPLIT   equ $6801
SPLIT_AT equ $6802
SCROLL  equ $6804
VECTOR  equ $6805
STICKS  equ $6808
NOTES   equ $6C00
CONTROL equ $6C0F

start_interrupts:
        ret

machine_test:
        ld hl,t_asic
        call print
        di
        ld hl,.key              ; what unlocks it
        ld bc,CRTREG
        ld d,17
.unlock: ld a,(hl)
        inc hl
        out (c),a
        dec d
        jr nz,.unlock
        ld a,$38
        ld (PAGE),a             ; in the RAM for now
        ld bc,GATE+$B8          ; the registers in the second quarter
        out (c),c
        ld hl,PAGE
        ld (hl),$A5             ; a sprite's dot has four bits
        ld a,(hl)
        cp $05
        jr z,.there
        ld bc,GATE+$A0
        out (c),c
        ei
        ld hl,t_none
        jp print
.there: ld e,0
        ld hl,COLOURS
        ld (hl),$C9
        ld a,(hl)
        cp $C9
        jr z,.colour
        inc e
.colour: inc hl
        ld (hl),$FF
        ld a,(hl)
        cp $0F
        jr z,.colour2
        inc e
.colour2: ld (hl),0
        dec hl
        ld (hl),0
        ld a,(STICKS)           ; nothing plugged in
        cp $3F
        jr z,.sticks
        inc e
.sticks: ld a,(STICKS+5)
        or a
        jr z,.sprites
        inc e
.sprites: ld hl,PAGE            ; sixteen by sixteen, each in its own colours
.dot:   ld a,l
        rrca
        rrca
        rrca
        rrca
        xor l
        add a,h
        ld (hl),a
        inc l
        jr nz,.dot
        inc h
        ld a,h
        cp (PAGE>>8)+16
        jr nz,.dot
        ld hl,COLOURS+34        ; their fifteen
        ld b,15
        ld a,$1F
.ink:   ld (hl),a
        inc hl
        ld (hl),b
        inc hl
        add a,$2B
        djnz .ink
        ld ix,$6000
        ld b,16
        ld hl,8
.place: push bc                 ; 40 dots apart, twice as wide and then twice as high too
        push ix
        pop bc
        ld a,l
        ld (bc),a
        inc c
        ld a,h
        ld (bc),a
        inc c
        ld a,146
        ld (bc),a
        inc c
        xor a
        ld (bc),a
        inc c
        ld a,c
        rrca
        rrca
        rrca
        and 1
        add a,$09
        ld (bc),a
        ld bc,8
        add ix,bc
        ld bc,40
        add hl,bc
        pop bc
        djnz .place
        ld hl,SPLIT_AT          ; the last line is one from further up
        ld (hl),($3000+18*80)>>8
        inc hl
        ld (hl),($3000+18*80)&255
        ld a,191
        ld (SPLIT),a
        push de                 ; the interrupts a picture has without and with a line of its own
        ei
        call pictures
        ld a,100
        ld (LINE),a
        call pictures
        xor a
        ld (LINE),a
        ld b,3
        call wait
        pop de

        ld hl,.tune             ; the three channels play
        ld de,TUNE
        ld bc,.tune_end-.tune
        ldir
        ld hl,NOTES
        ld b,3
        ld de,TUNE
.channel: ld (hl),e
        inc l
        ld (hl),d
        inc l
        ld (hl),b
        inc l
        inc l
        ld a,e
        add a,(.tune_end-.tune)/3
        ld e,a
        djnz .channel
        ld e,7
        ld a,AYPORTS|$38
        call ay_write
        di                      ; each says when it is done: wait for the bits
        ld a,$07
        ld (CONTROL),a
        ld hl,0
.play:  ld a,(CONTROL)
        and $70
        cp $70
        jr z,.done
        ld b,40
.pause: djnz .pause
        inc hl
        ld a,h
        or a
        jp p,.play
.done:  push af
        ld a,$70
        ld (CONTROL),a
        ld e,7
        ld a,AYPORTS|$3F
        call ay_write
        ld bc,GATE+$A0          ; the RAM again
        out (c),c
        ei
        pop af
        cp $70
        push af
        ld hl,t_tune
        call print
        pop af
        call verdict
        ld a,(PAGE)
        cp $38
        jp verdict

.key:   db $01,$00,$FF,$77,$B3,$51,$A8,$D4,$62,$39,$9C,$46,$2B,$15,$8A,$CD,$EE

; two tones and noise: registers, rests of so many lines, a chord repeated, an interrupt with the end
.tune:  dw $00C8,$0100,$080C, $2003, $1008,$080A,$1008,$0806,$4001, $4030
        dw $0296,$0300,$090B, $2005, $1005,$0908,$1005,$0904,$4001, $4030
        dw $0608,$0A06,$1010, $2004, $1004,$0A09,$1008,$0A00,$4001, $4030
.tune_end:

pictures:                       ; how many interrupts there are in the next four pictures
        ld d,2
        call .ends
        xor a
        ld (INTERRUPTS),a
        ld d,4
        call .ends
        ld a,(INTERRUPTS)
        call hex
        ld a,' '
        jp putc
.ends:  ld b,PPIB>>8            ; D times the picture's end, without the interrupts that count them
.not:   in a,(c)
        rra
        jr c,.not
.yet:   in a,(c)
        rra
        jr nc,.yet
        dec d
        jr nz,.ends
        ret

key_wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,0
t_asic: db 13,"ASIC ",0
t_tune: db "TUNE ",0
