; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the NCR Decision Mate V, 8K in the place of any version of the start-up ROM; the letters for the
; character ROM come after it, and after those the first bytes of the monochrome board's ROM, which differ. The ROM lies over
; the first 8K of every bank and stays there. It tests the main board's memory above itself, counts the banks and tests one,
; sets the uPD7220 up for twenty lines of text over eighty lines of picture, measures a picture's time by the 8253, reads a DMA
; register, starts the drives and lets the 8253 stop them, seeks on a drive with nothing in it, draws seven bands of colour,
; hands the machine to the 8088 if there is one, sounds the loudspeaker, and writes what the keyboard sends.
; Nothing interrupts the Z80 on this machine.
        cpu z80
MARK    equ $F110               ; what the 8088 leaves: $8088, and a byte that is 0 if the memory it tested is good
ROW     equ $F101
COLUMN  equ $F102
LOG     equ $F109               ; where the next character goes in WRITTEN, which has all of the text
SEEN    equ $F10B               ; how many banks answer
FIRST   equ $F10C               ; the 8253's count at a picture's start
WRITTEN equ $F400
STACK   equ $FF00
GDC     equ $A0                 ; status and parameters; commands go to the next
TEXT    equ 0                   ; the uPD7220's words: the text
PICTURE equ $2000               ; and the picture's first plane
BAND    equ 400                 ; ten lines of forty words

        org 0
        di
        ld a,$FC                ; a character's attributes on the colour board: white on black
        jp begin
        db 0,0
begin:  ld i,a
        ld hl,$2000
        ld de,$E000
        exx
        ld hl,$2000
        ld de,$E000
        ld ix,tested
        jp ramtest
        include "../common/z80_ram.asm"
tested: ld sp,STACK
        push af
        xor a
        ld hl,ROW
        ld (hl),a
        inc hl
        ld (hl),a
        ld hl,WRITTEN
        ld (LOG),hl

; ---- the banks: each gets its number, and those that still have it are there ----
        ld b,8
        ld c,$E7
.mark:  out (c),a
        ld a,c
        ld ($4000),a
        dec c
        djnz .mark
        ld b,8
        ld c,$E7
        ld d,0
.count: out (c),a
        ld a,($4000)
        cp c
        jr nz,.gone
        inc d
.gone:  dec c
        djnz .count
        out ($E0),a
        ld a,d
        ld (SEEN),a
        ld e,2                  ; no second bank to test
        cp 2
        jr c,.banks
        out ($E1),a
        ld hl,$2000
        ld de,$E000
        exx
        ld hl,$2000
        ld de,$E000
        ld ix,.second
        jp ramtest
.second:
        out ($E0),a
        ld e,a
.banks: push de

; ---- the picture ----
        ld hl,setup
        call commands
        ld hl,TEXT
        call place
        ld hl,fill_text
        call commands
        ld a,' '
        call parameter
        ld a,i
        call parameter
        ld hl,planes            ; the picture's three planes, empty
.plane: ld e,(hl)
        inc hl
        ld d,(hl)
        inc hl
        ld a,d
        or e
        jr z,.shown
        push hl
        ex de,hl
        call place
        ld hl,fill_picture
        call commands
        pop hl
        jr .plane
.shown: ld hl,show
        call commands

        ld hl,t_title
        call print
        pop de
        pop af
        call verdict
        ld hl,t_banks
        call print
        ld a,(SEEN)
        call hex
        ld a,e
        cp 2
        jr z,.timer
        ld a,' '
        call putc
        ld a,e
        call verdict

; ---- a picture's time, in the 500 kHz of the 8253's third counter ----
.timer: ld hl,t_timer
        call print
        ld a,$B4
        out ($83),a
        xor a
        out ($82),a
        out ($82),a
        call picture
        call count
        ld (FIRST),hl
        call picture
        call count
        ex de,hl
        ld hl,(FIRST)
        or a
        sbc hl,de
        call hexword

        ld hl,t_dma
        call print
        out ($2C),a
        ld a,$AA
        out ($22),a
        ld a,$55
        out ($22),a
        out ($2C),a
        in a,($22)
        call hex
        in a,($22)
        call hex

; ---- the drives: started, and stopped by the 8253's first counter three pictures later ----
        ld hl,t_motor
        call print
        ld a,$3A
        out ($83),a
        ld a,3
        out ($80),a
        xor a
        out ($80),a
        call state
        out ($14),a
        call state
        ld b,8
.turn:  call picture
        djnz .turn
        call state

; ---- the disk controller: back to track 0, and to track 5 ----
        ld hl,t_disk
        call print
        out ($14),a
        call drain
        ld hl,seeks
        ld b,3
        call todisk             ; the step rate and so on
        ld b,2
        call seek
        ld b,3
        call seek

; ---- seven bands in the picture ----
        ld hl,bands
.band:  ld e,(hl)
        inc hl
        ld d,(hl)
        inc hl
        ld a,d
        or e
        jr z,.other
        push hl
        ex de,hl
        call place
        ld hl,fill_band
        call commands
        pop hl
        jr .band

; ---- the 8088 ----
.other: ld a,$7F
        out ($00),a             ; a lamp
        ld hl,t_8088
        call print
        in a,($13)
        and 2
        jr z,.is
        ld hl,t_none
        call print
        jr listen
.is:    ld hl,0
        ld (MARK),hl
        out ($D0),a             ; it has the machine until it gives it back
        nop
        ld hl,(MARK)
        call hexword
        ld a,' '
        call putc
        ld a,(MARK+2)
        call verdict

listen: in a,($41)
        and 2
        jr nz,listen
        ld a,40                 ; a tone
        out ($40),a
        ld hl,t_keys
        call print
key:    in a,($41)
        rra
        jr nc,key
        in a,($40)
        call hex
        jr key

; Until a picture's vertical synchronisation begins
picture:
        in a,(GDC)
        and $20
        jr nz,picture
.low:   in a,(GDC)
        and $20
        jr z,.low
        ret
; HL: the third counter's count
count:  ld a,$80
        out ($83),a
        in a,($82)
        ld l,a
        in a,($82)
        ld h,a
        ret
; The status port's low half, written
state:  in a,($13)
        and $0F
        call hex
        ld a,' '
        jp putc

; Commands of the disk controller from HL: B bytes. seek: and what they lead to
seek:   call todisk
        ld bc,0
.wait:  in a,($13)
        and 8
        jr nz,.done
        dec bc
        ld a,b
        or c
        jr nz,.wait
        ld a,'-'                ; it never said that it was done
        jp putc
.done:  push hl
        ld hl,t_sense
        ld b,1
        call todisk
        pop hl
        call diskbyte
        call hex
        cp $80
        ret z
        call diskbyte
        jp hex
; What the controller has to say of itself after its reset, taken away
drain:  ld hl,t_sense
        ld b,1
        call todisk
        call diskbyte
        cp $80
        ret z
        call diskbyte
        jr drain
diskbyte:
        in a,($50)
        and $C0
        cp $C0
        jr nz,diskbyte
        in a,($51)
        ret
todisk: in a,($50)
        and $C0
        cp $80
        jr nz,todisk
        ld a,(hl)
        inc hl
        out ($51),a
        djnz todisk
        ret

; ---- the picture ----
command:
        push af
        call room
        pop af
        out (GDC+1),a
        ret
parameter:
        push af
        call room
        pop af
        out (GDC),a
        ret
room:   in a,(GDC)
        and 2
        jr nz,room
        ret
; HL: how many parameters, a command and they, and so on up to $FF
commands:
        push bc
.next:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.end
        ld b,a
        ld a,(hl)
        inc hl
        call command
        inc b
.more:  dec b
        jr z,.next
        ld a,(hl)
        inc hl
        call parameter
        jr .more
.end:   pop bc
        ret
; HL: the address that the next words go to, once the last figure is done
place:  in a,(GDC)
        and 12
        cp 4
        jr nz,place
        ld a,$49
        call command
        ld a,l
        call parameter
        ld a,h
        jp parameter

putc:   push hl
        push de
        push bc
        ld hl,(LOG)
        ld (hl),a
        inc hl
        ld (LOG),hl
        ld hl,(ROW)             ; L: the row, H: the column
        cp 10
        jr z,.line
        ld c,a
        ex de,hl
        ld l,e
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl               ; 16 rows
        push hl
        add hl,hl
        add hl,hl
        ld b,h
        ld a,l
        pop hl
        add a,l                 ; 80
        ld l,a
        ld a,b
        adc a,h
        ld h,a
        ld e,d
        ld d,0
        add hl,de
        call place
        ld hl,across
        call commands
        ld a,c
        call parameter
        ld a,i
        call parameter
        ld hl,(ROW)
        inc h
        ld a,h
        cp 72
        jr c,.done
.line:  ld h,0
        inc l
.done:  ld (ROW),hl
        pop bc
        pop de
        pop hl
        ret
        include "../common/z80_print.asm"

; 109 characters and 421 lines in all; twenty rows of text and eighty lines of picture from PICTURE
setup:  db 8,$0E, $14,78,$87,$18,13,5,$90,$31
        db 1,$47, 80
        db 3,$4B, $8F,$20,$78
        db 8,$70, 0,0,0,$14, lo(PICTURE),hi(PICTURE),0,$45
        db 0,$6F, 1,$46,0, $FF
show:   db 3,$49,0,0,0
        db 2,$4A,$FF,$FF
        db 0,$6B,$FF
fill_text:
        db 2,$4A,$FF,$FF
        db 3,$4C,2,lo(PICTURE-1),hi(PICTURE-1)
        db 0,$20,$FF
fill_picture:
        db 2,$4A,$FF,$FF
        db 3,$4C,2,lo(8*BAND-1),hi(8*BAND-1)
        db 2,$20,0,0,$FF
fill_band:
        db 2,$4A,$FF,$FF
        db 3,$4C,2,lo(BAND-1),hi(BAND-1)
        db 2,$20,$FF,$FF,$FF
across: db 2,$4A,$FF,$FF, 1,$4C,2, 0,$20,$FF
; The planes: green, red and blue. The monochrome board has the first alone, and finds it again at the others' addresses.
planes: dw PICTURE, PICTURE+$4000, PICTURE+$8000, 0
; Green, red, blue, yellow, cyan, magenta and white
bands:  dw PICTURE, PICTURE+3*BAND, PICTURE+4*BAND, PICTURE+6*BAND
        dw PICTURE+$4000+BAND, PICTURE+$4000+3*BAND, PICTURE+$4000+5*BAND, PICTURE+$4000+6*BAND
        dw PICTURE+$8000+2*BAND, PICTURE+$8000+4*BAND, PICTURE+$8000+5*BAND, PICTURE+$8000+6*BAND
        dw 0
seeks:  db $03,$DF,$02, $07,0, $0F,0,5
t_sense: db $08

t_title: db "TEST ROM - DECISION MATE V",10,"RAM ",0
t_banks: db 10,"BANKS ",0
t_timer: db 10,"PICTURE ",0
t_dma:  db 10,"DMA ",0
t_motor: db 10,"MOTORS ",0
t_disk: db 10,"DISK ",0
t_8088: db 10,"8088 ",0
t_none: db "NONE",0
t_keys: db 10,"KEYS ",0
        ds $2000-$,$FF

; ---- the character ROM: 128 characters of 16 lines ----
        ds $200,0
        font 16, tall, mirror
        ds $200,0

; ---- how the monochrome board's ROM begins: a character has no attributes there ----
        di
        ld a,0
        jp begin
        db 0,0
