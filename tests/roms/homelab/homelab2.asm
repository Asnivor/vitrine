; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the HomeLab 2: 8K in the place of its four chips. The processor makes the picture itself, so
; the first thing here is the NMI routine that does it: 25 lines of text and then 16 lines of dots. It writes:
;   the RAM's end and whether it is good, the same for the 1K of text, what the tape gives when there is none;
;   loops counted between two NMIs, which is what the picture leaves of the processor's time;
;   the keyboard's eight lines, each the last that wasn't FF, and the RESET key; and all the 256 characters.
        cpu z80
PICTURE_OFF equ $3E3F
PICTURE_ON equ $3F3F            ; and the text mode; it answers the NMI too
DOTS_ON equ $3939
PULSE   equ $3CFF
RESET_KEY equ $3838
KEYS    equ $3A00
TEXT    equ $C001               ; the first character that is shown
SCREEN  equ $E001               ; where the processor runs to show it
TAPE    equ $E883
DOTS    equ $6000
COLUMNS equ 40
LINES   equ 25
DOT_LINES equ 16
VAR     equ $4100
FRAMES  equ VAR                 ; NMIs so far
CURSOR  equ VAR+2
LINE    equ VAR+4               ; where the cursor's line starts
KEYSAT  equ VAR+6               ; where the keys are shown
SEEN    equ VAR+8               ; the keyboard's lines

        org $0000
        di
        jp start

        org $0030               ; a line of dots is over
        pop hl                  ; where it ended is where the next one is
        djnz .go
        jp dots_done
.go:    jp (hl)

        org $0038               ; a line of text is over: the next of the same characters is 1K on
        pop hl
        add hl,de
        jr c,.next
        jp (hl)
.next:  ld a,l                  ; that was the eighth
        add a,COLUMNS
        ld l,a
        ld a,h
        adc a,$E0
        ld h,a
        djnz .more
        jp text_done
.more:  jp (hl)

        org $0066               ; the picture
        push af
        push bc
        push de
        push hl
        ld a,(FRAMES)
        inc a
        ld (FRAMES),a
        ld (PICTURE_ON),a
        ld b,LINES
        ld de,$0400-COLUMNS
        ld hl,SCREEN
        jp (hl)
text_done:
        ld (DOTS_ON),a
        ld b,DOT_LINES
        ld hl,$E000
        jp (hl)
dots_done:
        ld (PICTURE_ON),a       ; the counters start again
        pop hl
        pop de
        pop bc
        pop af
        retn

start:  ld (PICTURE_OFF),a
        ld hl,$8000             ; 16K or 32K
        ld (hl),$55
        ld a,(hl)
        cp $55
        ld hl,$4000
        ld de,$4000
        jr nz,.size
        ld de,$8000
.size:  exx
        ld hl,$8000
        ld a,(hl)
        cp $55
        ld hl,$4000
        ld de,$4000
        jr nz,.test
        ld de,$8000
.test:  exx
        ld ix,.tested
        jp ramtest
.tested:
        ld sp,VAR               ; HL is where the RAM ends
        push hl
        push af
        ld hl,$C000
        ld de,$0400
        exx
        ld hl,$C000
        ld de,$0400
        exx
        ld ix,.text
        jp ramtest
.text:  push af
        ld hl,$C000
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp $C4
        jr nz,.clear
        ld hl,TEXT
        ld (CURSOR),hl
        ld (LINE),hl
        ld hl,t_title
        call print
        pop bc
        pop de
        pop hl
        push bc
        push de
        call hexword
        ld a,' '
        call putc
        pop af
        call verdict
        ld hl,t_text
        call print
        pop af
        call verdict
        ld hl,t_tape
        call print
        ld a,(TAPE)
        call hex

; ---- three tones, in the picture's absence: a pulse every so many cycles ----
        ld hl,t_sound
        call print
        ld c,3
        ld a,100
.tone:  push af
        ld e,a
        ld d,250
.pulse: ld (PULSE),a
        ld b,e
.pause: djnz .pause
        dec d
        jr nz,.pulse
        pop af
        srl a
        dec c
        jr nz,.tone

; ---- the dots: every byte there is ----
        ld hl,DOTS
        ld de,DOT_LINES*COLUMNS
.dots:  ld (hl),l
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.dots

; ---- and all the characters ----
        ld hl,TEXT+12*COLUMNS
        xor a
.all:   ld (hl),a
        inc hl
        inc a
        jr nz,.all

        ld (PICTURE_ON),a       ; the NMIs come from here on
        ld hl,t_loops
        call print
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loops: inc de                  ; 34 cycles
        ld a,(FRAMES)
        cp l
        jr z,.loops
        ex de,hl
        call hexword

        ld hl,SEEN
        ld b,8
.none:  ld (hl),$FF
        inc hl
        djnz .none
        ld hl,t_keys
        call print
        ld hl,(CURSOR)
        ld (KEYSAT),hl
        ld hl,t_done
        call print

keys:   ld a,(FRAMES)
        ld l,a
.frame: ld a,(FRAMES)
        cp l
        jr z,.frame
        ld hl,(KEYSAT)
        ld (CURSOR),hl
        ld ix,SEEN
        ld de,KEYS+$FE
        ld b,8
.line:  ld a,(de)
        cp $FF
        jr z,.idle
        ld (ix+0),a
.idle:  ld a,(ix+0)
        call hex
        ld a,' '
        call putc
        inc ix
        rlc e                   ; the next line's address line
        djnz .line
        ld a,(RESET_KEY)
        and 1
        jr z,keys
        ld hl,t_reset
        call print
        jr keys

putc:   push hl
        push de
        push af
        cp 10
        jr z,.next
        ld hl,(CURSOR)
        ld (hl),a
        inc hl
        jr .set
.next:  ld hl,(LINE)
        ld de,COLUMNS
        add hl,de
        ld (LINE),hl
.set:   ld (CURSOR),hl
        pop af
        pop de
        pop hl
        ret

t_title: db "VITRINE TEST ROM - HOMELAB 2",10,10,"RAM 4000 TO ",0
t_text: db 10,"TEXT AT C000 ",0
t_tape: db 10,"NO TAPE: ",0
t_sound: db 10,"SOUND: THREE TONES",0
t_loops: db 10,"LOOPS ",0
t_keys: db 10,"KEYS ",0
t_done: db 10,10,"DONE",0
t_reset: db "RESET",0

        include "../common/z80_print.asm"
        include "../common/z80_ram.asm"
