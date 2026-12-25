; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Byte of Brest: 16K where BASIC is, then its two PROMs, DD66 (512 bytes: which parts of
; the ROM are corrected) and DD71 (2K: the corrections). It writes what it finds on the screen and, as characters, in
; RAM at LOG:
;   the RAM; the loops from one interrupt to the next, in RAM that the video delays and in RAM that it doesn't; two
;   bytes of the ROM before and after the joystick's port is read, which the button "COMPATIBLE" chooses between; that
;   port; the synthesizer, which counts the processor's clock; what port $FF, where nothing is, reads; and then, with
;   its three voices playing, each key that goes down as its half-row and its bit.
        cpu z80
LOG     equ $B800               ; everything printed
VARS    equ $BE00
FRAMES  equ VARS                ; frame interrupts so far
CURX    equ VARS+2
CURY    equ VARS+3
LOGP    equ VARS+4
SPARE   equ VARS+6
STACK   equ VARS
HIGH    equ $9000               ; code that runs in RAM
LOW     equ $7000               ; where Sinclair's ULA would delay it
SYNTH   equ $8E                 ; the synthesizer's counters: $8E, $AE, $CE, and its control word at $EE
CONTROL equ $EE
JOYSTICK equ $1F
PRESSED equ $3000               ; corrected with the button pressed
RELEASED equ $3080              ; and with it released
SEEN    equ VARS+16             ; the eight half-rows as they last were

        org $0000
        di
        jp begin

        org $0038
        push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        pop hl
        pop af
        ei
        ret

        org $0080
        include "../common/zx48_start.asm"
        ld hl,ramcode
        ld de,HIGH
        ld bc,ramcode_end-ramcode
        ldir
        ld hl,count_code
        ld de,LOW
        ld bc,count_end-count_code
        ldir

; ---- time ----
        ld hl,t_loops
        call print
        ei
        call HIGH+count_code-ramcode
        call hexword
        ld hl,t_low_ram
        call print
        call LOW
        call hexword
        di

; ---- the PROMs ----
        ld hl,t_rom
        call print
        call two_bytes
        in a,(JOYSTICK)
        ld c,a
        ld hl,t_after
        call print
        call two_bytes
        ld hl,t_joystick
        call print
        ld a,c
        call hex

; ---- the synthesizer: 1000 clocks between two readings of its first counter ----
        ld hl,t_synth
        call print
        ld a,$34                ; counter 0, two bytes, mode 2
        out (CONTROL),a
        xor a
        out (SYNTH),a           ; 65536
        out (SYNTH),a
        call latched
        ld b,72                 ; 7 + 71 * 13 + 8 = 938 T-states, and what latched takes
.wait:  djnz .wait
        ex de,hl
        call latched
        ex de,hl
        or a
        sbc hl,de
        call hexword
        ld hl,t_open
        call print
        in a,($FF)
        call hex

        ld hl,voices            ; a chord of C
        ld bc,$0900+CONTROL
.voice: ld a,(hl)
        ld c,a
        inc hl
        ld a,(hl)
        inc hl
        out (c),a
        djnz .voice

; ---- the keys ----
        ld hl,t_keys
        call print
        ei
keys:   halt
        ld hl,SEEN
        ld bc,$FEFE
.row:   in a,(c)
        and $BF                 ; (the tape's bit)
        ld d,a
        ld a,(hl)
        cpl
        or d                    ; a key newly down has a 0
        ld (hl),d
        cp $FF
        jr z,.next
        cpl
        ld e,a
        push bc
        push hl
        ld a,b
        cpl
        call hex
        ld a,e
        call hex
        ld a,' '
        call putc
        pop hl
        pop bc
.next:  inc hl
        rlc b
        jr c,.row
        jr keys

two_bytes:
        ld a,(PRESSED)
        call hex
        ld a,' '
        call putc
        ld a,(RELEASED)
        jp hex

; HL: the first counter, latched
latched:
        xor a
        out (CONTROL),a
        in a,(SYNTH)
        ld l,a
        in a,(SYNTH)
        ld h,a
        ret

voices: db CONTROL,$36, SYNTH,$45, SYNTH,$1A            ; 6725: 520 Hz
        db CONTROL,$76, $AE,$D8, $AE,$14                ; 5336: 656 Hz
        db CONTROL,$B6, $CE,$84, $CE,$11                ; 4484: 781 Hz

; ---- what runs from RAM: nothing in it calls the ROM ----
ramcode:
        include "../common/zx48_count.asm"
        include "../common/z80_ram.asm"
ramcode_end:

        include "../common/zx48_screen.asm"

t_title: db "VITRINE TEST ROM - THE BYTE",10,10,0
t_ram:  db "RAM ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_low_ram: db "  AT 7000 ",0
t_rom:  db 10,"ROM ",0
t_after: db "  THEN ",0
t_joystick: db 10,"JOYSTICK ",0
t_synth: db 10,"SYNTHESIZER ",0
t_open: db 10,"PORT FF ",0
t_keys: db 10,"KEYS",10,0

        org PRESSED
        db $01
        org RELEASED
        db $02

; DD66: a byte for each 128 of the ROM, first with the button pressed, then released. Bit 4: BASIC's stays; bits 0-3:
; which 128 of DD71 stand in for it.
        org $4000
        ds PRESSED/128,$10
        db $03
        ds 127-PRESSED/128,$10
        ds 128,$10
        ds RELEASED/128,$10
        db $04
        ds 127-RELEASED/128,$10
        ds 128,$10
; DD71
        org $4200+3*128
        db $A3
        org $4200+4*128
        db $B4
