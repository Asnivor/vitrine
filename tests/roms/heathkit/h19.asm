; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own program for Heath's H19 terminal, 4K in the place of 444-46. It tests the terminal and then shows what
; the computer sends, so that the computer's test ROM can say what it found:
;   line 0       the title
;   line 1       the 256 bytes of working RAM, the 2K behind the picture and its mirror, the 6845's registers
;   line 2       loops counted between two pictures (the processor's speed), the two blocks of switches
;   lines 3-6    all 256 characters, plain and reversed
;   lines 8-22   the computer's words: CR and LF start a line, BEL rings the bell
;   line 24      each key's code as it comes from the keyboard ROM; the wires of CAPS LOCK, BREAK, OFF LINE, CTRL, SHIFT
;                and REPEAT, 1 = seen down
; A character $11 tells the computer that the terminal is ready. Only the 8080's instructions are used.
        cpu z80
SWITCH1 equ $00
SWITCH2 equ $20
SERIAL  equ $40                 ; an 8250
CRTC    equ $60                 ; with $04 added the picture's end interrupts
KEYCODE equ $80
KEYWIRE equ $A0
CLICK   equ $C0
BELL    equ $E0
SCRATCH equ $4000
VIDEO   equ $C000
WORDS   equ VIDEO+8*80
KEYS    equ VIDEO+24*80
WIRES   equ KEYS+72

FRAMES  equ SCRATCH             ; variables; the stack comes down from the other end
CURSOR  equ SCRATCH+2           ; where the next character goes
LINE    equ SCRATCH+4           ; the start of its line
KEYAT   equ SCRATCH+6           ; where the next key's code goes
SEEN    equ SCRATCH+8

        org $0000
        di
        jp start

        org $0066               ; the picture has ended
        push af
        ld a,(FRAMES)
        inc a
        ld (FRAMES),a
        pop af
        ret

; ---- memory, before there is a stack: the faults wait in C ----
start:  ld c,0                  ; bit 0: the working RAM, bit 1: the picture's, bit 2: its mirror
        ld hl,SCRATCH
.fill:  ld a,l
        xor $5A
        ld (hl),a
        inc l
        jp nz,.fill
.check: ld a,l
        xor $5A
        cp (hl)
        jp z,.good
        ld c,1
.good:  cpl
        ld (hl),a
        cp (hl)
        jp z,.good2
        ld c,1
.good2: inc l
        jp nz,.check
        ld hl,VIDEO
.vfill: ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $C8
        jp nz,.vfill
        ld hl,VIDEO
.vcheck: ld a,l
        xor h
        cp (hl)
        jp z,.vgood
        ld a,c
        or 2
        ld c,a
.vgood: ld (hl),' '             ; and leaves spaces
        inc hl
        ld a,h
        cp $C8
        jp nz,.vcheck
        ld a,$A6                ; the 2K stand eight times between $C000 and $FFFF
        ld ($CFFF),a
        ld a,($FFFF)
        cp $A6
        jp z,.mirror
        ld a,c
        or 4
        ld c,a
.mirror: ld a,' '
        ld ($C7FF),a

        ld sp,SCRATCH+$100
        ld hl,0
        ld (FRAMES),hl
        ld (SEEN),hl
        ld hl,WORDS
        ld (CURSOR),hl
        ld (LINE),hl
        ld hl,KEYS+5
        ld (KEYAT),hl

; ---- the 6845: 97 characters by 264 lines, or 317 for 50 Hz ----
        ld hl,crtc60
        in a,(SWITCH2)
        and $80
        jp z,.rate
        ld hl,crtc50
.rate:  ld b,0
.crtc:  ld a,b
        out (CRTC),a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        inc b
        ld a,b
        cp 16
        jp nz,.crtc
        in a,(SWITCH2)          ; a block for a cursor
        and 1
        jp z,.line
        ld a,10
        out (CRTC),a
        ld a,$60
        out (CRTC+1),a
.line:

; ---- what has been found ----
        ld de,VIDEO
        ld hl,t_title
        call text
        ld de,VIDEO+80
        ld hl,t_scratch
        call text
        ld a,c
        and 1
        call verdict
        ld hl,t_display
        call text
        ld a,c
        and 2
        call verdict
        ld hl,t_mirror
        call text
        ld a,c
        and 4
        call verdict
        ld hl,t_crtc            ; the cursor's place can be read again
        call text
        ld a,15
        out (CRTC),a
        ld a,$A5
        out (CRTC+1),a
        in a,(CRTC+1)
        cp $A5
        call verdict
        call show_cursor

; ---- every character ----
        ld hl,VIDEO+3*80
        ld b,0
.all:   ld (hl),b
        inc hl
        inc b
        jp nz,.all

; ---- the picture's interrupt ----
        ld a,15
        out (CRTC+4),a
        ld hl,FRAMES
        ld a,(hl)
.sync:  cp (hl)
        jp z,.sync
        ld a,(hl)
        ld bc,0
.loops: inc bc
        cp (hl)
        jp z,.loops
        ld a,15
        out (CRTC),a
        ld de,VIDEO+2*80
        ld hl,t_loops
        call text
        ld a,b
        call hex
        ld a,c
        call hex
        ld hl,t_switches
        call text
        in a,(SWITCH1)
        call hex
        ld a,' '
        ld (de),a
        inc de
        in a,(SWITCH2)
        call hex
        ld de,KEYS
        ld hl,t_keys
        call text

; ---- the click and the bell ----
        out (CLICK),a
        ld bc,2000              ; 24 ms
.wait:  dec bc
        ld a,b
        or c
        jp nz,.wait
        out (BELL),a

; ---- the serial line: eight bits, 9600 or 19,200 baud from 3.072 MHz ----
        ld a,$83
        out (SERIAL+3),a
        in a,(SWITCH1)
        and 15
        cp 13
        ld a,10
        jp z,.fast
        ld a,20
.fast:  out (SERIAL),a
        ld a,0
        out (SERIAL+1),a
        ld a,3
        out (SERIAL+3),a
        out (SERIAL+4),a        ; ready to send, and there
        ld a,0
        out (SERIAL+1),a
        in a,(SERIAL)           ; nothing from before counts
        in a,(KEYCODE)
        ld c,$11
        call send

; ---- for ever: characters from the line, keys to it ----
main:   in a,(SERIAL+5)
        and 1
        call nz,receive
        in a,(KEYWIRE)
        ld b,a
        and $80
        jp nz,.nokey
        in a,(KEYCODE)
        ld c,a
        ld hl,(KEYAT)
        ld (hl),c
        inc hl
        ld a,l
        cp lo(WIRES)-2
        jp nz,.room
        ld hl,KEYS+5
.room:  ld (KEYAT),hl
        call send
.nokey: ld a,b                  ; all of these are low when down
        cpl
        and $7E
        ld b,a
        ld hl,SEEN
        ld a,(hl)
        or b
        cp (hl)
        jp z,main
        ld (hl),a
        ld hl,WIRES
        rrca
        ld b,6
.wire:  rrca
        ld (hl),'0'
        jp nc,.up
        ld (hl),'1'
.up:    inc hl
        dec b
        jp nz,.wire
        jp main

; ---- the parts used above ----
; C to the computer
send:   in a,(SERIAL+5)
        and $20
        jp z,send
        ld a,c
        out (SERIAL),a
        ret

receive:
        in a,(SERIAL)
        cp 7
        jp nz,.nobell
        out (BELL),a
        ret
.nobell: cp 13
        jp nz,.noreturn
        ld hl,(LINE)
        jp .moved
.noreturn: cp 10
        jp nz,.shown
        ld hl,(LINE)
        ld de,80
        add hl,de
        ld a,h                  ; past the last of its lines, which only a fault can bring about
        cp hi(KEYS)
        jp c,.newline
        ld hl,WORDS
.newline: ld (LINE),hl
        jp .moved
.shown: ld hl,(CURSOR)
        ld (hl),a
        inc hl
        ld a,h
        cp hi(KEYS)
        jp c,.moved
        ld a,l
        cp lo(KEYS)
        jp c,.moved
        ld hl,WORDS
.moved: ld (CURSOR),hl

; the 6845's cursor at CURSOR
show_cursor:
        ld hl,(CURSOR)
        ld a,14
        out (CRTC),a
        ld a,h
        and 7
        out (CRTC+1),a
        ld a,15
        out (CRTC),a
        ld a,l
        out (CRTC+1),a
        ret

; HL's text, up to a 0, at DE
text:   ld a,(hl)
        inc hl
        or a
        ret z
        ld (de),a
        inc de
        jp text

; GOOD if Z is set, else FAULT
verdict:
        ld hl,t_good
        jp z,text
        ld hl,t_fault
        jp text

; A in hexadecimal at DE
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,'0'
        cp '9'+1
        jp c,.put
        add a,'A'-'9'-1
.put:   ld (de),a
        inc de
        ret

; across: characters, shown, sync's place and width; down: rows, lines over, shown, sync's place; not interlaced, ten
; lines to a row; a blinking cursor on the ninth line; from address 0
crtc60: db 96,80,83,8,25,4,25,25,0,9,$68,8,0,0,0,0
crtc50: db 96,80,83,8,30,7,25,27,0,9,$68,8,0,0,0,0

t_title: db "VITRINE TEST ROM - HEATH H19 TERMINAL",0
t_scratch: db "WORKING RAM ",0
t_display: db "  DISPLAY RAM ",0
t_mirror: db "  MIRROR ",0
t_crtc: db "  6845 ",0
t_loops: db "LOOPS A PICTURE ",0
t_switches: db "  SWITCHES ",0
t_keys: db "KEYS ",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
