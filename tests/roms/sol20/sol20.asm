; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sol-20: 2K in the place of SOLOS. The picture's 16 lines have what it finds:
;   line 0       the title
;   line 1       the RAM from 0 up, as far as it goes (up to $BFFF), and whether there is some above the picture
;   line 2       the 1K of the system's own RAM; the picture's, tested before anything is drawn
;   line 3       loops counted while the serial port sends a character: the processor's speed
;   line 4       the same for the cassettes' interface, at 1200 baud and at 300
;   line 5       the sense switches; the loudspeaker on the INTE line: a low, a middle and a high tone
;   lines 7-10   all 256 characters, plain and as cursors
;   line 11      DONE, once the picture has been turned through all sixteen lines and darkened from the top
;   lines 12-14  each key's code
;   line 15      with the LOCAL key down, what the serial port sends comes back to it: the last key's code again
; Only the 8080's instructions are used.
        cpu z80
SERST   equ $F8                 ; the serial port: status, data
SERIAL  equ $F9
STATUS  equ $FA                 ; written, the recorders' motors and speed
TAPE    equ $FB
KEYDATA equ $FC
PRINTER equ $FD
SCROLL  equ $FE
SENSE   equ $FF
SYSTEM  equ $C800
VIDEO   equ $CC00
HIGH    equ $D000
RAM_FIRST equ $00
RAM_END equ $C0
AT      equ SYSTEM              ; where the next character goes
KEYAT   equ SYSTEM+2
STACK   equ VIDEO

        org $C000
        di                      ; the machine shows the ROM at 0 until it has jumped to where it belongs
        jp start
start:  xor a
        out (SCROLL),a
        out (STATUS),a
        include "../common/ram8080.asm"
found:  ld d,0                  ; bit 0: a fault in the system's RAM, bit 1: in the picture's
        ld hl,SYSTEM
.fill:  ld a,l                  ; both of them at once, 2K
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp hi(HIGH)
        jp nz,.fill
        ld hl,SYSTEM
.check: ld a,l
        xor h
        cp (hl)
        jp nz,.bad
        cpl
        ld (hl),a
        cp (hl)
        jp z,.good
.bad:   ld a,h
        cp hi(VIDEO)
        ld a,d
        jp c,.system
        or 2
        jp .fault
.system: or 1
.fault: ld d,a
.good:  ld (hl),' '
        inc hl
        ld a,h
        cp hi(HIGH)
        jp nz,.check
        ld sp,STACK
        push bc
        push de

        ld hl,VIDEO
        ld (AT),hl
        ld hl,t_title
        call print
        ld hl,VIDEO+64
        ld (AT),hl
        ld hl,t_ram
        call print
        pop de
        pop bc
        push de
        ld h,b                  ; the last address of the RAM
        ld l,0
        dec hl
        call hex4
        call space
        ld a,c
        or a
        call verdict
        ld hl,t_high            ; 12K from $D000
        call print
        ld hl,HIGH
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        jp nz,.none
.hfill: ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        or a
        jp nz,.hfill
        ld bc,HIGH
        ld d,0
.hcheck: ld a,(bc)
        xor c
        xor b
        or d
        ld d,a
        inc bc
        ld a,b
        or a
        jp nz,.hcheck
        ld a,d
        or a
        call verdict
        jp .high
.none:  ld hl,t_none
        call print
.high:

        ld hl,VIDEO+2*64
        ld (AT),hl
        ld hl,t_system
        call print
        pop de
        ld a,d
        and 1
        call verdict
        ld hl,t_video
        call print
        ld a,d
        and 2
        call verdict

; ---- how long a character takes: two are given, and the count is until there is room for a third ----
        ld hl,VIDEO+3*64
        ld (AT),hl
        ld hl,t_serial
        call print
        ld a,'V'
        out (SERIAL),a
.first: in a,(SERST)
        and $80
        jp z,.first
        ld a,'V'
        out (SERIAL),a
        ld hl,0
.loops: inc hl
        in a,(SERST)
        and $80
        jp z,.loops
        call hex4
        ld hl,VIDEO+4*64
        ld (AT),hl
        ld hl,t_tape
        call print
        xor a
        call tape
        ld a,$20
        call tape

; ---- the switches, the printer and the loudspeaker ----
        ld hl,VIDEO+5*64
        ld (AT),hl
        ld hl,t_sense
        call print
        in a,(SENSE)
        call hex
        ld a,'V'
        out (PRINTER),a
        ld hl,t_sound
        call print
        ld hl,200               ; periods
        ld c,120                ; the delay of half a period
        call tone
        ld hl,300
        ld c,60
        call tone
        ld hl,400
        ld c,30
        call tone

; ---- every character ----
        ld hl,VIDEO+7*64
        ld b,0
.all:   ld (hl),b
        inc hl
        inc b
        jp nz,.all

; ---- the scroll register: the first line in its low half, the dark ones in its high ----
        ld b,0
.turn:  ld a,b
        out (SCROLL),a
        call pause
        ld a,b
        add a,$11
        ld b,a
        cp $10
        jp nz,.turned
        ld b,0
.turned: ld a,b
        or a
        jp nz,.turn
        xor a
        out (SCROLL),a
        ld hl,VIDEO+11*64
        ld (AT),hl
        ld hl,t_done
        call print

; ---- the keyboard, for ever ----
        ld hl,VIDEO+12*64
        ld (KEYAT),hl
keys:   in a,(SERST)            ; what came back
        and $40
        jp z,.nothing
        ld hl,VIDEO+15*64
        ld (AT),hl
        ld hl,t_local
        call print
        in a,(SERIAL)
        call hex
.nothing: in a,(STATUS)
        and 1                   ; low when a key has been pressed
        jp nz,keys
        ld hl,(KEYAT)
        ld (AT),hl
        in a,(KEYDATA)
        out (SERIAL),a
        call hex
        ld hl,(AT)
        ld a,l                  ; after three lines, the first again
        cp $C0
        jp nz,.room
        ld hl,VIDEO+12*64
.room:  ld (KEYAT),hl
        jp keys

; ---- the parts used above ----
; the cassettes' interface at the speed A says
tape:   out (STATUS),a
        ld a,$55
        out (TAPE),a
.first: in a,(STATUS)
        and $80
        jp z,.first
        ld a,$55
        out (TAPE),a
        ld hl,0
.loops: inc hl
        in a,(STATUS)
        and $80
        jp z,.loops
        call hex4

space:  ld a,' '
; A on the screen
putc:   push hl
        ld hl,(AT)
        ld (hl),a
        inc hl
        ld (AT),hl
        pop hl
        ret

; HL periods, each half as long as C says
tone:   ei
        ld b,c
.high:  dec b
        jp nz,.high
        di
        ld b,c
.low:   dec b
        jp nz,.low
        dec hl
        ld a,h
        or l
        jp nz,tone
        ret

; about two pictures
pause:  ld hl,2800
.wait:  dec hl
        ld a,h
        or l
        jp nz,.wait
        ret

        include "../common/text8080.asm"

t_title: db "VITRINE TEST ROM - SOL-20",0
t_ram:  db "RAM TO ",0
t_high: db "  FROM D000 ",0
t_none: db "NONE",0
t_system: db "SYSTEM RAM ",0
t_video: db "  PICTURE RAM ",0
t_serial: db "LOOPS A SERIAL CHARACTER ",0
t_tape: db "LOOPS A TAPE CHARACTER ",0
t_sense: db "SENSE ",0
t_sound: db "  SOUND: THREE TONES",0
t_done: db "DONE",0
t_local: db "BACK FROM THE SERIAL PORT ",0
