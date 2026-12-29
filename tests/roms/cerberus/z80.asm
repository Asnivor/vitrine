; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test program for the CERBERUS's Z80. CAT loads it at 0205 and starts it. It writes a pattern through
; the low and high RAM and sums what it reads back; fills the screen with all 256 characters, whose colours come from
; their numbers; redraws character 65 once eight 50 Hz interrupts have gone by; asks CAT for a tone that does not
; wait and one that does; lists the first file of the card; counts loops between two interrupts and shows the count
; as four hexadecimal digits; and shows each key pressed in the mailbox.
        cpu z80
        org $0205

SCREEN  equ $F800
CHARS   equ $F000
VAR     equ $0400
TICKS   equ VAR                 ; 50 Hz interrupts so far
RESULT  equ VAR+$20
BUF     equ VAR+$10             ; the mailbox's four bytes

start:  ld sp,$07FF
        di
        ld a,$C3
        ld ($0066),a            ; the NMI service routine: JP handler
        ld hl,handler
        ld ($0067),hl
        xor a
        ld (TICKS),a

        ; memory: a pattern through $0500 and $8600, and the sum of both blocks read back
        ld b,0
        ld hl,$0500
fill50: ld a,l
        xor $5A
        ld (hl),a
        inc l
        djnz fill50
        ld b,0
        ld hl,$8600
fill86: ld a,l
        xor $A5
        ld (hl),a
        inc l
        djnz fill86
        ld b,0
        ld hl,$0500
        ld c,0
sum50:  ld a,(hl)
        add a,c
        ld c,a
        inc l
        djnz sum50
        ld b,0
        ld hl,$8600
sum86:  ld a,(hl)
        add a,c
        ld c,a
        inc l
        djnz sum86
        ld a,c
        ld (RESULT),a

        ; all 256 characters, twice over and more, across the 1200 cells of the screen
        ld hl,SCREEN
        ld de,1200
        ld b,0
tokens: ld (hl),b
        inc hl
        inc b
        dec de
        ld a,d
        or e
        jr nz,tokens

        ; character 65 gets another shape once eight interrupts have gone by
w1:     ld a,(TICKS)
        cp 8
        jr c,w1
        ld hl,CHARS+65*8
        ld de,newglyph
        ld bc,8
        ldir
w2:     ld a,(TICKS)
        cp 12
        jr c,w2

        ; the mailbox: a tone of 400 Hz for 200 ms that waits for CAT
        ld a,(TICKS)
        ld (RESULT+2),a
        ld hl,400
        ld (BUF),hl
        ld hl,4
        ld (BUF+2),hl
        ld hl,BUF
        ld ($0203),hl
        ld a,1
        ld ($0202),a
p2:     ld a,($0202)
        cp 1
        jr z,p2
        ld (RESULT+3),a
        ld a,(TICKS)
        ld b,a
        ld a,(RESULT+2)
        ld c,a
        ld a,b
        sub c
        ld (RESULT+4),a
        ; and one of 440 Hz for a second that does not wait for CAT
        ld hl,440
        ld (BUF),hl
        ld hl,20
        ld (BUF+2),hl
        ld hl,BUF
        ld ($0203),hl
        ld a,$7E
        ld ($0202),a
p1:     ld a,($0202)
        cp $7E
        jr z,p1
        ld (RESULT+1),a

        ; the card's directory: open, then the first entry
        ld a,5
        ld ($0202),a
p3:     ld a,($0202)
        cp 5
        jr z,p3
        ld (RESULT+5),a
        ld hl,BUF
        ld ($0203),hl
        ld a,6
        ld ($0202),a
p4:     ld a,($0202)
        cp 6
        jr z,p4
        ld (RESULT+6),a
        ld a,(BUF)
        ld (RESULT+7),a
        ld a,(BUF+1)
        ld (RESULT+8),a
        ld a,(BUF+4)
        ld (RESULT+9),a

        ; loops counted between two interrupts
        ld a,(TICKS)
        ld c,a
wt:     ld a,(TICKS)
        cp c
        jr z,wt
        ld c,a
        ld hl,0
cnt:    inc hl
        ld a,(TICKS)
        cp c
        jr z,cnt
        ld (RESULT+10),hl
        ld hl,SCREEN+29*40+20
        push hl
        ld a,h
        call show
        pop hl
        ld a,l
        call show

        ; keys for ever after: show the character at row 30, column 31
forever:
        ld a,($0200)
        or a
        jr z,forever
        xor a
        ld ($0200),a
        ld a,($0201)
        ld (RESULT+12),a
        ld hl,SCREEN+29*40+30
        ld (hl),a
        jr forever

; two hexadecimal characters at (HL), and HL on by two; A is spent
show:   ld b,a
        rrca
        rrca
        rrca
        rrca
        and $0F
        call nibble
        ld a,b
        and $0F
nibble: add a,'0'
        cp '9'+1
        jr c,nibok
        add a,7
nibok:  ld (hl),a
        inc hl
        ret

handler:
        push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        retn

newglyph:
        db $FF,$81,$81,$81,$81,$81,$81,$FF
