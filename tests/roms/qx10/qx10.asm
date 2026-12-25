; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Epson QX-10, 2K in the place of either version of the start-up ROM. The QX-16's takes 4K:
; behind the QX-10's come the tests of its other memory, and the 8088 takes over from there (bios.asm). The letters for the
; character ROM are at the end. It tests the 8K of RAM that is always there and moves itself into them, then tests the four banks and
; whether they are four, and the battery's memory. It counts the fast timer's interrupts in a second of the slow one's, reads a
; DMA register and the clock, seeks on a drive with nothing in it, prints a line, and draws figures and bars; then it sounds the
; loudspeaker and writes what the keyboard sends. The interrupts are CALLs from the two 8259s.
; With the monochrome card the text is characters, over a picture; with the colour card the letters are drawn.
        cpu z80
HOME    equ $E000
TABLE   equ $F000               ; the interrupts' jumps: eight, and the second controller's eight from $20 on
QX16    equ HOME+$800           ; there: $16, and then the program for the QX-16
CARD    equ $F100               ; 1 for the colour card
ROW     equ $F101
COLUMN  equ $F102
FAST    equ $F103
SLOW    equ $F105
DISK    equ $F106               ; not 0 once the disk controller has interrupted
IN      equ $F107               ; where the next character from the keyboard goes in RING, and where the next comes from
OUT     equ $F108
LOG     equ $F109               ; where the next character goes in WRITTEN, which has all of the text
RING    equ $F200
WRITTEN equ $F400
STACK   equ $FF00
GDC     equ $38                 ; status and parameters; commands go to the next
FONT    equ 32

        org HOME                ; but it starts at 0
        di
        ld a,$10
        out ($18),a
        ld hl,HOME
        ld de,$2000
        exx
        ld hl,HOME
        ld de,$2000
        ld ix,moved-HOME
        jp ramtest-HOME
moved:  ex af,af'
        ld hl,0
        ld de,HOME
        ld bc,$1000             ; the QX-10 has nothing more to give: its ROM again, or RAM
        ldir
        jp main
        include "../common/z80_ram.asm"

main:   ld sp,STACK
        ex af,af'
        push af
        ld a,1
        out ($1C),a             ; the ROM out
        ld a,$10
.bank:  out ($18),a
        ex af,af'
        ld hl,0
        ld de,$E000
        exx
        ld hl,0
        ld de,$E000
        ld ix,.tested
        jp ramtest
.tested:
        push af
        ex af,af'
        ld ($4000),a
        add a,a
        jr nc,.bank
        ld a,$10
        ld b,0
.own:   out ($18),a
        ld hl,$4000
        cp (hl)
        jr z,.is
        ld b,1
.is:    add a,a
        jr nc,.own
        push bc
        ld a,$10
        out ($18),a
        ld a,1
        out ($20),a
        ld hl,$8000
        ld de,$800
        exx
        ld hl,$8000
        ld de,$800
        ld ix,.battery
        jp ramtest
.battery:
        ld (TABLE),a            ; until the text begins
        xor a
        out ($20),a

        ld hl,CARD
        ld (hl),a
        ld de,CARD+1
        ld bc,8
        ldir
        ld hl,WRITTEN
        ld (LOG),hl
        in a,($2C)
        and 1
        ld (CARD),a
        ld hl,mono
        jr z,.card
        dec a
        ld (line+4),a           ; every dot is a line's width under the last: no flag for the mixed mode's pictures
        ld (box+4),a
        ld (arc+4),a
        ld (bar+8),a
        ld hl,colour
.card:  call commands
        call clear
        ld hl,show
        call commands

        ld hl,t_title
        call print
        ld a,(TABLE)
        ld c,a
        pop de                  ; D: whether the banks are four
        ld b,4
.fault: pop af                  ; the last first; one verdict for all
        or d
        ld d,a
        djnz .fault
        pop af
        call verdict
        ld hl,t_banks
        call print
        ld a,d
        call verdict
        ld hl,t_battery
        call print
        ld a,c
        call verdict

; ---- the interrupts ----
        ld hl,TABLE
        ld b,16
.entry: ld (hl),$C3
        inc hl
        ld (hl),lo(stray)
        inc hl
        ld (hl),hi(stray)
        inc hl
        inc hl
        djnz .entry
        ld hl,onfast
        ld (TABLE+5),hl
        ld hl,onkey
        ld (TABLE+17),hl
        ld hl,ondisk
        ld (TABLE+25),hl
        ld hl,onslow
        ld (TABLE+$20+21),hl
        ld hl,ports
.port:  ld a,(hl)               ; how many, to which port, and they
        inc hl
        or a
        jr z,.ready
        ld b,a
        ld c,(hl)
        inc hl
        otir
        jr .port
.ready: im 0
        call drain
        ei

; ---- the fast timer's interrupts, 100 a second, in ten of the slow one's ----
        ld hl,t_timers
        call print
        ld a,(SLOW)
        ld b,a
.edge:  ld a,(SLOW)
        cp b
        jr z,.edge
        ld hl,0
        ld (FAST),hl
        add a,10
        ld b,a
.second:
        ld a,(SLOW)
        cp b
        jr nz,.second
        ld hl,(FAST)
        call hexword

        ld hl,t_dma
        call print
        out ($4C),a
        ld a,$AA
        out ($42),a
        ld a,$55
        out ($42),a
        out ($4C),a
        in a,($42)
        call hex
        in a,($42)
        call hex

        ld hl,t_clock
        call print
        ld hl,t_times
.clock: ld a,(hl)
        inc hl
        or a
        jr z,.disk
        out ($3D),a
        in a,($3C)
        call hex
        jr .clock

; ---- the disk drive: back to track 0, and to track 5 ----
.disk:  ld hl,t_disk
        call print
        out ($30),a
        ld hl,seeks
        ld b,3
        call todisk             ; the step rate and so on
        ld b,2
        call seek
        ld b,3
        call seek

        ld hl,t_printer
        call print
        in a,($15)
        call hex
        ld hl,t_line
        in a,($15)
        and $10                 ; no printer: it never takes a character
        jr nz,.printed
.print: in a,($16)
        rla
        jr nc,.print
        ld a,(hl)
        or a
        jr z,.printed
        inc hl
        out ($14),a
        ld a,1                  ; the strobe
        out ($17),a
        dec a
        out ($17),a
        jr .print
.printed:

; ---- figures, each in the next colour, and seven bars ----
        ld hl,figures
        ld c,1
.figure:
        ld a,(hl)
        inc hl
        ld d,(hl)
        inc hl
        ld e,a
        inc a
        jr z,.bars
        ld a,c
        call plane
        call at
        call commands
        rlc c
        jr .figure
.bars:  ld b,7
.bar:   ld c,1
.plane: ld a,b
        and c
        jr z,.dark
        ld a,c
        call plane
        ld a,b
        add a,a
        add a,24
        ld e,a
        ld d,0
        call at
        ld hl,bar
        call commands
.dark:  rlc c
        bit 3,c
        jr z,.plane
        djnz .bar
        ld a,2                  ; green again, for the text
        call plane

        ld a,(QX16)
        cp $16
        jp z,QX16+1
listen: ld a,$13                ; the loudspeaker's timer starts
        out ($18),a
        ld a,$5A                ; which the keyboard answers
        out ($10),a
        ld hl,t_keys
        call print
key:    ld a,(IN)
        ld hl,OUT
        cp (hl)
        jr z,key
        ld l,(hl)
        ld h,RING/256
        ld a,(hl)
        ld hl,OUT
        inc (hl)
        call hex
        jr key

; Commands of the disk controller from HL: B bytes. seek: and what they lead to
seek:   xor a
        ld (DISK),a
        call todisk
.wait:  ld a,(DISK)
        or a
        jr z,.wait
        call sense
        call hex
        ld a,e
        jp hex
todisk: in a,($34)
        and $C0
        cp $80
        jr nz,todisk
        ld a,(hl)
        inc hl
        out ($35),a
        djnz todisk
        ret
; A: what the disk controller's interrupt was about, E: the track
sense:  push hl
        ld hl,t_sense
        ld b,1
        call todisk
        pop hl
        call .byte
        cp $80
        ret z
        ld d,a
        call .byte
        ld e,a
        ld a,d
        ret
.byte:  in a,($34)
        and $C0
        cp $C0
        jr nz,.byte
        in a,($35)
        ret
drain:  call sense
        cp $80
        jr nz,drain
        ret

onfast: push af
        push hl
        ld hl,(FAST)
        inc hl
        ld (FAST),hl
        pop hl
        jr ended
onslow: push af
        ld a,(SLOW)
        inc a
        ld (SLOW),a
        ld a,$20
        out ($0C),a
        jr ended
ondisk: push af
        ld a,1
        ld (DISK),a
        jr ended
onkey:  push af
        push hl
.more:  in a,($12)
        rra
        jr nc,.none
        ld hl,IN
        ld l,(hl)
        ld h,RING/256
        in a,($10)
        ld (hl),a
        ld hl,IN
        inc (hl)
        jr .more
.none:  pop hl
ended:  ld a,$20
        out ($08),a
        pop af
stray:  ei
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
; A: the plane that is drawn in from now on, once the last figure is done
plane:  push af
.wait:  in a,(GDC)
        and 12
        cp 4
        jr nz,.wait
        pop af
        out ($2D),a
        ret
; The place for a figure: DE words, of 40 to a line, from the picture's start on
at:     push hl
        ld hl,$4000
        ld a,(CARD)
        or a
        jr z,.start
        ld hl,320*40
.start: add hl,de
        call place
        xor a
        call parameter
        pop hl
        ret
; HL: the address
place:  ld a,$49
        call command
        ld a,l
        call parameter
        ld a,h
        jp parameter
; All of the planes
clear:  ld c,4
.plane: ld a,c
        out ($2D),a
        ld b,4
.part:  ld hl,blank
        call commands
        djnz .part
        srl c
        jr nz,.plane
        ld a,2
        out ($2D),a
        ret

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
        ld a,(CARD)
        or a
        jr nz,.drawn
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
        xor a
        call parameter
        jr .next
.drawn: add hl,hl
        add hl,hl
        add hl,hl               ; 128
        push de
        ld d,h
        ld e,l
        add hl,hl
        add hl,hl
        add hl,de               ; 640
        pop de
        ld e,d
        ld d,0
        srl e
        push af
        add hl,de
        call place
        ld l,c
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,letters-FONT*8
        add hl,de
        ld b,8
        pop af
        ld a,$30                ; the word's first dots, or its others
        jr nc,.half
        ld a,$38
.half:  ld c,a
.dots:  ld a,$4C                ; two lines
        call command
        xor a
        call parameter
        ld a,1
        call parameter
        xor a
        call parameter
        ld a,c
        call command
        ld a,(hl)
        inc hl
        call parameter
        djnz .dots
.next:  ld hl,(ROW)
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

ports:  db 4,$03, $32,$76,$B6,$B6               ; the slow timers: one to trigger, two that go on
        db 2,$00, 240,0
        db 2,$01, 120,0
        db 2,$02, lo(19968),hi(19968)
        db 3,$07, $36,$76,$B6                   ; the loudspeaker's pitch, the keyboard's 1200 baud, the serial port's
        db 2,$04, lo(2048),hi(2048)
        db 2,$05, lo(1664),hi(1664)
        db 2,$06, 208,0
        db 1,$08, $15                           ; the interrupts' controllers: CALLs four apart
        db 3,$09, hi(TABLE),$80,0
        db 1,$0C, $35
        db 3,$0D, hi(TABLE),7,0
        db 1,$09, $2D
        db 1,$0D, $DF
        db 9,$12, $18, 4,$07, 3,$C1, 5,$68, 1,$18       ; the keyboard's channel: eight bits, and parity, even
        db 2,$17, $A2,$00
        db 1,$18, $12
        db 0

; 109 characters and 421 lines in all; the picture is 640 dots by 400
mono:   db 8,$0E, $14,78,$87,$18,13,5,$90,$31
        db 1,$47, 80
        db 3,$4B, $8F,$20,$78
        db 8,$70, 0,0,0,$14, 0,$40,0,$45        ; 320 lines of text, 80 of picture
        db 0,$6F, 1,$46,0, $FF
colour: db 8,$0E, $16,38,$83,$0C,6,5,$90,$31
        db 1,$47, 40
        db 3,$4B, 0,0,0
        db 4,$70, 0,0,0,$19
        db 0,$6F, 1,$46,0, $FF
show:   db 3,$49,0,0,0
        db 2,$4A,$FF,$FF
        db 0,$6B,$FF
blank:  db 2,$4A,$FF,$FF
        db 3,$4C,2,$FF,$3F
        db 2,$20,0,0,$FF
across: db 2,$4A,$FF,$FF, 1,$4C,2, 0,$20,$FF
; A word's place, and the figure. The $40 is for the mixed mode
figures:
        dw 10*40+1
        db 2,$78,$FF,$FF, 0,$23
line:   db 11,$4C,$09,100,$40,0,0,$9C,$3F,100,0,0,0     ; 100 across and 50 down
        db 0,$6C,$FF
        dw 10*40+9
box:    db 11,$4C,$40,3,$40,50,0,60,0,$FF,$3F,50,0      ; a rectangle
        db 0,$6C,$FF
        dw 55*40+16
arc:    db 11,$4C,$22,28,$40,39,0,78,0,$FF,$3F,0,0      ; an eighth of a circle
        db 0,$6C,$FF
        dw $FFFF
bar:    db 2,$4A,$FF,$FF
        db 3,$4C,0,59,$40
        db 2,$20,$FF,$FF,$FF
seeks:  db $03,$DF,$02, $07,0, $0F,0,5
t_sense: db $08
t_times: db 9,8,7,4,2,0

t_title: db "TEST ROM - QX-10",10,"RAM ",0
t_banks: db 10,"BANKS ",0
t_battery: db 10,"BATTERY RAM ",0
t_timers: db 10,"TIMERS ",0
t_dma:  db 10,"DMA ",0
t_clock: db 10,"CLOCK ",0
t_disk: db 10,"DISK ",0
t_printer: db 10,"PRINTER ",0
t_line: db "A LINE FOR THE PRINTER",13,10,0
t_keys: db 10,"KEYS ",0
letters: font 8, mirror
        ds QX16-$,$FF

; ---- the QX-16: its other 256K, and on to the 8088 ----
        db $16
        ld hl,t_other
        call print
        ld a,1
        out ($28),a             ; the other four banks
        ld hl,$4000
        ld a,$10
        out ($18),a
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr nz,.none
        ld c,0
        ld a,$10
.bank:  out ($18),a
        push af
        push bc
        ld hl,0
        ld de,HOME
        exx
        ld hl,0
        ld de,HOME
        ld ix,.tested
        jp ramtest
.tested:
        pop bc
        or c
        ld c,a
        pop af
        ld b,a
        cpl
        ld ($4000),a            ; and the first four have kept what they were given
        xor a
        out ($28),a
        ld a,($4000)
        cp b
        jr z,.kept
        ld c,1
.kept:  ld a,1
        out ($28),a
        ld a,b
        add a,a
        jr nc,.bank
        ld a,c
        or a
        call verdict
        jr .over
.none:  ld hl,t_none
        call print
.over:  xor a
        out ($28),a
        ld a,$12                ; and the fast timer goes on
        out ($18),a
        ld hl,t_8088
        call print
        di
        ld a,1
        out ($24),a             ; the 8088 has the machine now
        nop
        ei
        jp listen
t_other: db 10,"OTHER 256K ",0
t_none: db "NONE",0
t_8088: db 10,"8088 HAS THE MACHINE",0
        ds HOME+$1000-$,$FF

; ---- the character ROM: 256 characters of 16 lines ----
        ds $200,0
        font 16, tall, mirror
        ds $A00,0
