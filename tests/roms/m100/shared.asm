; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the TRS-80 Model 100 and its relatives, whose 80C85 is written here as a Z80 with the 8080's instructions.
; Each model's file has the title, the display's part (screen_on and show, lcd44102.asm or lcd61830.asm) and
;   BANK_PORT, bank_values   what chooses the RAM's bank, and its three values
;   SERIAL_STATUS            the UART's
;   strobe                   gives the clock chip the command A (or read_clock does all of it)
; The words are in ASCII from $FC00 on, 40 to a row. After READY the last row has the nine rows of keys, low when pressed.

WORDS   equ $FC00
STACK   equ WORDS
PLACE   equ $FF00               ; in the words
TICKS   equ $FF02
FAULTS  equ $FF04
LINES   equ $FF05               ; what port B has beside the choice of a key's row or a display's chip
SPARE   equ $FF06               ; six bytes for show

PORTS   equ $B0                 ; the 8155: its command, ports A, B and C, and the timer
CHOICE  equ $B1
CONTROL equ $B2
INPUTS  equ $B3
COUNT   equ $B4
KEYS    equ $E8
QUIET   equ $C4                 ; port B: the serial port shut, and the loudspeaker without the timer
TONE    equ $E0

start:  di
        ld sp,$0000
        jp begin
        ds $24-$,0
        ret                     ; the power switch
        ds $2C-$,0
        ret
        ds $34-$,0
        ret
        ds $3C-$,0
        push hl                 ; the clock's pulses
        ld hl,(TICKS)
        inc hl
        ld (TICKS),hl
        pop hl
        ei
        ret

begin:  ld a,QUIET
        out (CONTROL),a
        ld a,$43                ; A and B are outputs; the timer stands still
        out (PORTS),a
        ld hl,$8000             ; where does the RAM begin?
.find:  ld (hl),$5A
        ld a,(hl)
        cp $5A
        jp nz,.next
        ld (hl),$A5
        ld a,(hl)
        cp $A5
        jp z,.found
.next:  ld a,h
        add a,4
        ld h,a
        jp .find
.found: ld d,h
        ld e,0
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        or a
        jp nz,.fill
        ld h,d
.check: ld a,l
        xor h
        cp (hl)
        jp z,.good
        ld e,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jp z,.good2
        ld e,1
.good2: inc hl
        ld a,h
        or a
        jp nz,.check

        ld hl,bank_values       ; each bank of it that there is keeps its number
        ld b,3
.mark:  ld a,(hl)
        inc hl
        out (BANK_PORT),a
        ld a,b
        ld ($E000),a
        dec b
        jp nz,.mark
        ld hl,bank_values
        ld bc,$0300
.read:  ld a,(hl)
        inc hl
        out (BANK_PORT),a
        ld a,($E000)
        cp b
        jp nz,.other
        inc c
.other: dec b
        jp nz,.read
        ld a,(bank_values)
        out (BANK_PORT),a

        ld sp,STACK
        push bc
        push de
        ld hl,WORDS
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp hi(PLACE)
        jp nz,.clear
        ld a,QUIET
        ld (LINES),a
        call screen_on
        ld hl,t_title
        ld b,0
        call line
        ld hl,t_ram
        ld b,1
        call line
        pop de
        push de
        ld a,d
        ld l,0
        ld h,a
        call hex4
        ld a,' '
        call putc
        pop de
        ld a,e
        or a
        call verdict
        ld hl,t_banks
        call print
        pop bc
        ld a,c
        call hex

        ld hl,t_loops
        ld b,2
        call line
        ld a,$1B                ; the clock's pulses interrupt, from now on
        db $30                  ; (sim)
        ld hl,0
        ld (TICKS),hl
        ei
        ld a,2
        call wait
        ld a,(TICKS)
        ld b,a
        ld hl,0
.count: inc hl
        ld a,(TICKS)
        cp b
        jp z,.count
        call hex4
        ld hl,t_serial
        call print
        in a,(SERIAL_STATUS)
        call hex
        ld hl,t_clock
        ld b,3
        call line
        call read_clock

        ld hl,t_sound           ; four tones with the 8155's timer
        ld b,4
        call line
        ld hl,tones
.tone:  ld a,(hl)
        inc hl
        out (COUNT),a
        ld a,(hl)
        inc hl
        out (COUNT+1),a
        or a
        jp z,.quiet
        ld a,$C3
        out (PORTS),a
        ld a,TONE
        ld (LINES),a
        out (CONTROL),a
        ld a,20
        call wait
        jp .tone
.quiet: ld a,QUIET
        ld (LINES),a
        out (CONTROL),a
        ld a,$43
        out (PORTS),a
        ld hl,t_done
        call print
        ld hl,t_ready
        ld b,5
        call line

keys:   ld hl,t_keys
        ld b,6
        call line
        ld b,$FE
        ld c,1                  ; the ninth row is by port B
.row:   ld a,(LINES)
        and $FC
        or c
        out (CONTROL),a
        ld a,b
        out (CHOICE),a
        in a,(KEYS)
        call hex
        ld a,c
        or a
        jp z,keys
        ld a,b
        rlca
        ld b,a
        cp $FE
        jp nz,.row
        ld b,$FF
        ld c,0
        jp .row

; A ticks
wait:   push bc
        ld c,a
.next:  ld a,(TICKS)
        ld b,a
.same:  ld a,(TICKS)
        cp b
        jp z,.same
        dec c
        jp nz,.next
        pop bc
        ret

; HL's text on row B
line:   push hl
        ld hl,WORDS
        ld de,40
.row:   dec b
        jp m,.found
        add hl,de
        jp .row
.found: ld (PLACE),hl
        pop hl
        jp print

putc:   push af
        push bc
        push de
        push hl
        ld hl,(PLACE)
        ld (hl),a
        inc hl
        ld (PLACE),hl
        push af
        ld a,l                  ; its row in B and column in C
        sub lo(WORDS)+1
        ld l,a
        ld a,h
        sbc a,hi(WORDS)
        ld h,a
        ld de,-40
        ld b,-1
.row:   inc b
        add hl,de
        jp c,.row
        ld a,l
        add a,40
        ld c,a
        pop af
        ld l,a                  ; and its letter at HL
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters
        add hl,de
        call show
        pop hl
        pop de
        pop bc
        pop af
        ret

        include "../common/text8080.asm"
tones:  dw $4000+5585, $4000+2793, $4000+1862, $4000+1396, 0
t_ram:  db "RAM FROM ",0
t_banks: db " BANKS ",0
t_loops: db "LOOPS A TICK ",0
t_serial: db " SERIAL ",0
t_clock: db "CLOCK ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
