; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A test ROM for the ABC 800 family, 32K from 0. The last byte but one says which machine it is in (test.json takes it
; from tables.bin):
; 1 the ABC 800s (the C has no 6845) and Facit's DTC, 2 the ABC 802, 3 the ABC 806. It tests the memory, the characters' and the dots',
; what a program above &7800 sees there, the timer, the frame's length, the ABC 806's page map and colour PROM, and the keyboard;
; it draws dots under the text. The report is also in the RAM as plain text.
        cpu z80
SCREEN  equ $7800
WINDOW  equ $4000               ; the dots take the ROM's place below this, or as far as SCREEN on some
VARS    equ $F000
CURSOR  equ VARS                ; row, column
REPORT  equ VARS+2
TICKS   equ VARS+4
MACHINE equ VARS+6
SEEN    equ VARS+16             ; twelve lines of keys
ROWS    equ VARS+32             ; where the 24 rows begin
MOVED   equ $F100               ; what must run while the ROM is away
TEXT    equ $E000
KEYTEXT equ $E400
STACK   equ $FF00

DART_DATA equ $22               ; the keyboard's channel
DART    equ $23
CTC     equ $60
CRTC    equ $38
DTR     equ $80
WR5     equ $68                 ; eight bits, the transmitter on

        org 0
        di
        jp start

        org $10
vectors:                        ; the timer's, where the ROM always is
        dw tick,tick,tick,tick

        org $20
start:
        in a,(5)                ; a click from the speaker
        ld hl,crtc_values
        ld bc,$1000
.crtc:  ld a,c
        out (CRTC),a
        ld a,(hl)
        out (CRTC+1),a
        inc hl
        inc c
        djnz .crtc
        ld a,$07                ; white on black
        out ($35),a
        xor a
        out ($37),a             ; the dots' lines with the text's (all this is the 806's)
        ld hl,$8000
        ld de,$8000
        exx
        ld hl,$8000
        ld de,$8000
        ld ix,.tested
        jp ramtest
.tested:
        ld sp,STACK
        push af
        call model
        ld c,a
        dec a
        jr nz,.known
        ld a,14                 ; the ABC 800 C has the M's last ROMs, but no 6845 to answer
        out (CRTC),a
        in a,(CRTC-7)
        inc a
        jr nz,.known
        ld c,a
.known: ld a,c
        ld (MACHINE),a
        call rows
        call clear
        ld hl,TEXT
        ld (REPORT),hl
        ld hl,t_title
        call print
        ld a,(MACHINE)
        add a,a
        ld e,a
        ld d,0
        ld hl,names
        add hl,de
        ld a,(hl)
        inc hl
        ld h,(hl)
        ld l,a
        call print
        ld hl,t_ram
        call print
        pop af
        call verdict

        ld hl,t_screen
        call print
        call screen_test
        call verdict

        ld hl,moved
        ld de,MOVED
        ld bc,moved_end-moved
        ldir
        ld a,$18                ; the serial chip: reset, times 16, eight bits, the receiver on
        out (DART),a
        ld hl,dart_values
        ld bc,dart_count*256+DART
        otir
        ld a,(MACHINE)
        cp 2
        ld hl,t_dots
        jr nz,.window
        ld hl,t_low
.window:
        call print
        call MOVED
        call verdict

        ld a,(MACHINE)
        cp 2
        jr z,.timer
        ld hl,t_above
        call print
        call above
        call verdict
        ld a,(MACHINE)
        cp 3
        call z,extras

.timer: ld hl,t_timer
        call print
        ld a,hi(vectors)
        ld i,a
        im 2
        ld a,vectors
        out (CTC),a             ; the vectors
        ld a,$A7                ; interrupts, the clock by 256, a count to come
        out (CTC+1),a
        ld a,117                ; 100.2 a second
        out (CTC+1),a
        ld hl,0
        ld (TICKS),hl
        ei
.edge:  ld a,(TICKS)
        or a
        jr z,.edge
        ld de,0
.loop:  inc de                  ; 6 + 13 + 7 + 12 T-states
        ld a,(TICKS)
        cp 11
        jr nz,.loop
        di
        ld hl,-7876             ; 299520 T-states in ten, 38 a time and the interrupts between: 0.5% either way
        ld bc,80
        call within
        call verdict

        ld hl,t_frame
        call print
        call frame
        ld hl,-1669
        ld bc,20
        call within
        call verdict

        ld a,(MACHINE)
        cp 2
        call nz,draw
        ld hl,t_keys
        call print
        ld hl,(REPORT)
        ld (hl),0

; The keyboard sends the number of each contact that closes, and with bit 7 of each that opens.
keys:
        in a,(DART)
        rrca
        jr nc,keys
        in a,(DART_DATA)
        cp 96
        jr nc,keys
        ld e,a
        and 7
        ld b,a
        inc b
        ld a,$80
.bit:   rlca
        djnz .bit
        ld c,a
        ld a,e
        rrca
        rrca
        rrca
        and 15
        ld e,a
        ld d,0
        ld hl,SEEN
        add hl,de
        ld a,(hl)
        or c
        ld (hl),a
        ld hl,KEYTEXT
        ld (REPORT),hl
        ld hl,KEYROW*256
        ld (CURSOR),hl
        ld hl,t_seen
        call print
        ld hl,SEEN
        ld b,12
.show:  ld a,(hl)
        inc hl
        call hex
        djnz .show
        jr keys
KEYROW  equ 11

tick:   push hl
        ld hl,TICKS
        inc (hl)
        pop hl
        ei
        reti

; Z and A 0 if DE + HL is not further than BC from 0.
within: add hl,de
        add hl,bc
        push hl
        ld h,b
        ld l,c
        add hl,hl
        pop de
        or a
        sbc hl,de
        ld a,0
        ret nc
        inc a
        ret

; DE: how many times round 36 T-states from one vertical sync to the next, seen by the serial chip
frame:  in a,(DART)
        and $10
        jr nz,frame
.up:    in a,(DART)
        and $10
        jr z,.up
        ld de,0
.on:    inc de                  ; 6 + 11 + 7 + 12
        in a,(DART)
        and $10
        jr nz,.on
.off:   inc de
        in a,(DART)
        and $10
        jr z,.off
        ret

; The characters' memory, a K of it on the ABC 800 C: A 0 if it is good. It is cleared again by print's caller's rows.
screen_test:
        ld hl,TEXT+$800         ; what is there now
        ex de,hl
        ld hl,SCREEN
        ld bc,$800
        push hl
        push bc
        push de
        ldir
        ld b,8
        ld a,(MACHINE)
        or a
        jr nz,.size
        ld b,4
.size:  ld c,b
        ld hl,SCREEN
.fill:  ld a,l
        xor h
        xor $55
        ld (hl),a
        inc l
        jr nz,.fill
        inc h
        djnz .fill
        ld b,c
        ld hl,SCREEN
        ld e,0
.check: ld a,l
        xor h
        xor $55
        cp (hl)
        jr z,.good
        ld e,1
.good:  inc l
        jr nz,.check
        inc h
        djnz .check
        ld a,e
        pop hl
        pop bc
        pop de
        ldir
        ret

; The rows' addresses: 80 apart, or as the ABC 800 C's circuit has them. It clears nothing.
rows:   ld a,(MACHINE)
        or a
        ld hl,ROWS
        jr z,.teletext
        ld de,SCREEN
        ld b,24
.next:  ld (hl),e
        inc hl
        ld (hl),d
        inc hl
        ld a,80
        add a,e
        ld e,a
        jr nc,.same
        inc d
.same:  djnz .next
        ret
.teletext:
        ld de,SCREEN
.third: ld b,8
.row:   ld (hl),e
        inc hl
        ld (hl),d
        inc hl
        ld a,$80
        add a,e
        ld e,a
        jr nc,.same2
        inc d
.same2: djnz .row
        ld d,hi(SCREEN)
        ld a,e
        add a,40
        ld e,a
        cp 120
        jr nz,.third
        ret

clear:  ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,$7FF
        ld (hl),' '
        ldir
        ld hl,0
        ld (CURSOR),hl
        ld hl,SEEN
        ld b,12
.seen:  ld (hl),0
        inc hl
        djnz .seen
        ret

; A character, and into the report; 10 is a new line, a space there. Keeps all but A.
putc:   push hl
        push de
        push af
        cp 10
        jr nz,.keep
        ld a,' '
.keep:  ld hl,(REPORT)
        ld (hl),a
        inc hl
        ld (REPORT),hl
        ld de,(CURSOR)          ; E the column, D the row
        pop af
        cp 10
        jr nz,.char
        ld e,0
        inc d
        jr .end
.char:  push de
        ld hl,ROWS
        ld e,d
        ld d,0
        add hl,de
        add hl,de
        ld e,(hl)
        inc hl
        ld d,(hl)
        pop hl
        push hl
        ld h,0
        add hl,de
        ld (hl),a
        pop de
        inc e
.end:   ld (CURSOR),de
        pop de
        pop hl
        ret

; The ABC 806's: a page of its dots' memory turned on at &C000, and the PROM that says the dots' colours
extras: ld hl,t_page
        call print
        ld b,$C0
        ld c,$34
        ld a,$FF-4              ; page 4 is at &4000 of the dots
        out (c),a
        ld hl,$C123
        ld (hl),$11             ; the RAM
        ld a,$80
        out ($36),a
        ld (hl),$22             ; the page
        xor a
        out ($36),a
        ld a,(hl)
        cp $11
        jr nz,.bad
        call MOVED+page_byte-moved
        cp $22
        ld a,0
        jr z,.said
.bad:   ld a,1
.said:  call verdict
        ld hl,t_prom
        call print
        ld hl,dot_colours
        ld b,0
        ld e,b
.prom:  ld c,$37
        in a,(c)
        and 15
        cp (hl)
        jr z,.right
        ld e,1
.right: inc hl
        inc b
        ld a,b
        cp 16
        jr nz,.prom
        ld a,e
        jp verdict

; Every colour of dot in a frame of eight bars, from the 150th line down
draw:   ld a,(MACHINE)
        cp 3
        jr z,.wide
        xor a
        out (6),a
        out (7),a               ; the PROM's first four colours
        ld hl,150*64
        ld de,64*256+80
        jp MOVED+bars-moved
.wide:  ld bc,$1007             ; the sixteen registers: pairs of dots of one colour
.register:
        dec b
        ld a,b
        and 7
        ld e,a
        rlca
        rlca
        rlca
        rlca
        or e
        out (c),a
        ld a,b
        or a
        jr nz,.register
        ld hl,150*128
        ld de,128*256+80
        jp MOVED+bars-moved

; What runs in the RAM, since the ROM goes away. None of it has an address of its own in it but by `moved`.
moved:
        ld a,5
        out (DART),a
        ld a,WR5+DTR
        out (DART),a
        ld hl,0
        ld de,WINDOW
        exx
        ld hl,0
        ld de,WINDOW
        ld ix,MOVED+.after-moved
        jr ramtest_moved
.after: push af
        ld hl,0
        ld de,1
        ld bc,WINDOW-1
        ld (hl),0
        ldir
        pop af
        ld b,a
        ld a,5
        out (DART),a
        ld a,WR5
        out (DART),a
        ld a,b
        ret

page_byte:
        ld a,5
        out (DART),a
        ld a,WR5+DTR
        out (DART),a
        ld a,($4123)
        ld b,a
        ld a,5
        out (DART),a
        ld a,WR5
        out (DART),a
        ld a,b
        ret

; HL the first line, D its length, E how many: each byte is the number of its eighth, in both halves
bars:   ld a,5
        out (DART),a
        ld a,WR5+DTR
        out (DART),a
.line:  ld b,0
.byte:  ld a,b                  ; 0 to 7 across
        bit 7,d
        jr nz,.wide
        rlca
.wide:  rrca
        rrca
        rrca
        rrca
        and 7
        ld c,a
        bit 7,d
        jr nz,.nibbles
        and 3                   ; the four pairs of dots alike
        ld c,a
        rlca
        rlca
        or c
        ld c,a
.nibbles:
        ld a,c
        rlca
        rlca
        rlca
        rlca
        or c
        ld (hl),a
        inc hl
        inc b
        ld a,b
        cp d
        jr nz,.byte
        dec e
        jr nz,.line
        ld a,5
        out (DART),a
        ld a,WR5
        out (DART),a
        ret

ramtest_moved:
        include "../common/z80_ram.asm"
moved_end:

        include "../common/z80_print.asm"

names:  dw t_800c,t_800m,t_802,t_806
t_title: db "VITRINE TEST ROM - ",0
t_800c: db "ABC 800 C",10,0
t_800m: db "ABC 800 M",10,0
t_802:  db "ABC 802",10,0
t_806:  db "ABC 806",10,0
t_ram:  db "RAM 32K ",0
t_screen: db 10,"CHARACTER RAM ",0
t_low:  db 10,"LOWER RAM ",0
t_dots: db 10,"DOT RAM ",0
t_above: db 10,"DOTS FROM 7800 UP ",0
t_page: db 10,"PAGE MAP ",0
t_prom: db 10,"COLOUR PROM ",0
t_timer: db 10,"TIMER ",0
t_frame: db 10,"FRAME ",0
t_keys: db 10,"PRESS KEYS",0
t_seen: db "KEYS ",0
crtc_values: db 127,80,100,9, 30,3,24,27, 0,9,$20,0, 0,0,0,0
dart_values: db 4,$44, 1,0, 3,$C1, 5,WR5
dart_count equ 8
dot_colours: db 0,1,2,4, 0,3,5,6, 0,7,1,2, 0,1,6,7

        org $7800
; A program here has the dots' memory below &4000, for what it reads and writes, without the window.
above:  ld hl,$0100
        ld a,$A5
        ld (hl),a
        cp (hl)
        ld a,1
        ret nz
        ld hl,$0100
        ld (hl),0
        xor a
        ret

; Which machine: only a program here can see the ROM behind the characters.
        org $7FFD
model:  ld a,0
        ret
